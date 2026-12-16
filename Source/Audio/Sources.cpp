#include "Sources.h"
#include "Core/ChildProcessPipe.h"
#include "Core/Log.h"
#include <mutex>

namespace rosa
{
//==============================================================================
bool DeviceInput::start (Callback cb, juce::String& error)
{
    callback = std::move (cb);
    auto* dev = manager.getCurrentAudioDevice();
    if (dev == nullptr)
    {
        error = "No hay tarjeta de sonido seleccionada";
        return false;
    }
    if (dev->getActiveInputChannels().countNumberOfSetBits() == 0)
    {
        error = "El dispositivo '" + dev->getName() + "' no tiene entradas activas";
        return false;
    }
    rate = dev->getCurrentSampleRate();
    manager.addAudioCallback (this);
    registered = true;
    return true;
}

void DeviceInput::stop()
{
    if (registered)
    {
        manager.removeAudioCallback (this);
        registered = false;
    }
}

juce::String DeviceInput::describe() const
{
    if (auto* dev = manager.getCurrentAudioDevice())
        return dev->getTypeName() + ": " + dev->getName() + "  ("
               + juce::String (dev->getCurrentSampleRate(), 0) + " Hz, bloque "
               + juce::String (dev->getCurrentBufferSizeSamples()) + ")";
    return "Tarjeta de sonido (sin seleccionar)";
}

void DeviceInput::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    rate = d->getCurrentSampleRate();
}

void DeviceInput::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOut; ++c)
        if (out[c] != nullptr)
            juce::FloatVectorOperations::clear (out[c], numSamples);

    // Tomar las dos primeras entradas activas
    const float* chans[2] = { nullptr, nullptr };
    int found = 0;
    for (int c = 0; c < numIn && found < 2; ++c)
        if (in[c] != nullptr)
            chans[found++] = in[c];

    if (found > 0 && callback)
        callback (chans, found, numSamples, rate);
}

//==============================================================================
bool NetworkInput::start (Callback cb, juce::String& error)
{
    if (url.isEmpty())
    {
        error = "No se indico la URL del stream";
        return false;
    }
    callback = std::move (cb);
    running = true;
    thread = std::thread ([this] { run(); });
    return true;
}

void NetworkInput::stop()
{
    running = false;
    {
        std::lock_guard<std::mutex> l (processLock);
        if (process != nullptr) process->terminate();
    }
    if (thread.joinable()) thread.join();
}

void NetworkInput::run()
{
    constexpr int frames = 1024;
    std::vector<juce::int16> pcm ((size_t) frames * 2);
    juce::AudioBuffer<float> buf (2, frames);

    auto emitSilence = [&] (int ms)
    {
        // Mantiene el flujo vivo hacia los encoders mientras se reconecta
        buf.clear();
        const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
        auto next = juce::Time::getMillisecondCounterHiRes();
        while (running && juce::Time::getMillisecondCounterHiRes() < end)
        {
            callback (buf.getArrayOfReadPointers(), 2, frames, (double) rate);
            next += frames * 1000.0 / rate;
            const auto wait = next - juce::Time::getMillisecondCounterHiRes();
            if (wait > 0) juce::Thread::sleep ((int) wait);
        }
    };

    while (running)
    {
        juce::String cmd;
        cmd << quoteArg (ffmpeg) << " -hide_banner -loglevel error"
            << " -reconnect 1 -reconnect_streamed 1 -reconnect_delay_max 5"
            << " -i " << quoteArg (url)
            << " -vn -f s16le -ar " << rate << " -ac 2 pipe:1";

        auto p = std::make_unique<ChildProcessPipe>();
        juce::String err;
        if (! p->start (cmd, err))
        {
            Log::error ("Fuente", err);
            emitSilence (3000);
            continue;
        }
        {
            std::lock_guard<std::mutex> l (processLock);
            process = std::move (p);
        }
        Log::info ("Fuente", "Recibiendo stream " + url);

        const int bytesPerBlock = frames * 2 * 2;
        int have = 0;
        auto* raw = reinterpret_cast<char*> (pcm.data());
        while (running)
        {
            const int n = process->read (raw + have, bytesPerBlock - have);
            if (n <= 0) break;
            have += n;
            if (have == bytesPerBlock)
            {
                auto* l = buf.getWritePointer (0);
                auto* r = buf.getWritePointer (1);
                for (int i = 0; i < frames; ++i)
                {
                    l[i] = pcm[(size_t) i * 2] / 32768.0f;
                    r[i] = pcm[(size_t) i * 2 + 1] / 32768.0f;
                }
                callback (buf.getArrayOfReadPointers(), 2, frames, (double) rate);
                have = 0;
            }
        }

        auto tail = process->getStderrTail().trim();
        {
            std::lock_guard<std::mutex> l (processLock);
            process->kill();
            process.reset();
        }
        if (running)
        {
            Log::warn ("Fuente", "Se corto el stream de entrada" + (tail.isNotEmpty() ? ": " + tail : juce::String()) + ". Reintentando...");
            emitSilence (3000);
        }
    }
}

//==============================================================================
bool ToneInput::start (Callback cb, juce::String&)
{
    callback = std::move (cb);
    running = true;
    thread = std::thread ([this]
    {
        constexpr int frames = 512;
        juce::AudioBuffer<float> buf (2, frames);
        double phase = 0.0;
        const double inc = juce::MathConstants<double>::twoPi * 1000.0 / rate;
        const float amp = juce::Decibels::decibelsToGain (-18.0f);
        auto next = juce::Time::getMillisecondCounterHiRes();
        while (running)
        {
            for (int i = 0; i < frames; ++i)
            {
                const float v = amp * (float) std::sin (phase);
                phase += inc;
                if (phase > juce::MathConstants<double>::twoPi) phase -= juce::MathConstants<double>::twoPi;
                buf.setSample (0, i, v);
                buf.setSample (1, i, v);
            }
            callback (buf.getArrayOfReadPointers(), 2, frames, rate);
            next += frames * 1000.0 / rate;
            const auto wait = next - juce::Time::getMillisecondCounterHiRes();
            if (wait > 1) juce::Thread::sleep ((int) wait);
        }
    });
    return true;
}

void ToneInput::stop()
{
    running = false;
    if (thread.joinable()) thread.join();
}
} // namespace rosa
