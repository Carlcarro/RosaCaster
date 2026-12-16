#include "EncoderInstance.h"
#include "Codecs.h"
#include "Core/Log.h"

namespace rosa
{
namespace
{
    constexpr int fifoFrames = 48000 * 8;   // ~8 segundos de margen
}

EncoderInstance::EncoderInstance (const EncoderConfig& c, const StationInfo& globalStation, const juce::String& ff)
    : juce::Thread ("Encoder " + c.name),
      config (c),
      station (c.overrideStation ? c.station : globalStation),
      ffmpegPath (ff),
      fifo (fifoFrames)
{
    fifoData.allocate ((size_t) fifoFrames * (size_t) fifoChannels, true);
}

EncoderInstance::~EncoderInstance()
{
    stopStreaming();
    stopThread (10000);
}

void EncoderInstance::setInputFormat (double sr, int ch)
{
    if (sr != inputRate.load() || ch != inputChannels.load())
    {
        inputRate = sr;
        inputChannels = ch;
        if (isOnAir() || state.load() == State::Connecting)
        {
            formatChanged = true;
            std::lock_guard<std::mutex> l (sessionLock);
            if (process != nullptr) process->terminate();
        }
    }
}

void EncoderInstance::startStreaming()
{
    if (wantRunning.exchange (true))
        return;
    wakeEvent.reset();
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::high);
}

void EncoderInstance::stopStreaming()
{
    if (! wantRunning.exchange (false) && ! isThreadRunning())
        return;

    signalThreadShouldExit();
    wakeEvent.signal();
    dataReady.signal();
    {
        std::lock_guard<std::mutex> l (sessionLock);
        if (process != nullptr) process->terminate();
    }
    // Si el envio quedo bloqueado en la red, cerrar el socket lo libera.
    if (! waitForThreadToExit (3000))
    {
        std::lock_guard<std::mutex> l (sessionLock);
        if (socket != nullptr) socket->close();
    }
    stopThread (5000);
    setState (State::Stopped, "Detenido");
}

void EncoderInstance::pushAudio (const juce::int16* data, int numFrames) noexcept
{
    if (! accepting.load (std::memory_order_acquire))
        return;

    int start1, size1, start2, size2;
    fifo.prepareToWrite (numFrames, start1, size1, start2, size2);
    const int written = size1 + size2;

    if (size1 > 0)
        std::memcpy (fifoData + (size_t) start1 * 2, data, (size_t) size1 * 2 * sizeof (juce::int16));
    if (size2 > 0)
        std::memcpy (fifoData + (size_t) start2 * 2, data + (size_t) size1 * 2, (size_t) size2 * 2 * sizeof (juce::int16));
    fifo.finishedWrite (written);

    if (written < numFrames)
        dropped += (numFrames - written);

    dataReady.signal();
}

void EncoderInstance::setState (State s, const juce::String& msg)
{
    state = s;
    std::lock_guard<std::mutex> l (statusLock);
    statusMessage = msg;
    if (s == State::OnAir)
        onAirSince = juce::Time::getCurrentTime();
}

EncoderInstance::Status EncoderInstance::getStatus() const
{
    Status s;
    s.state = state.load();
    s.bytesSent = bytesSent.load();
    s.listeners = listeners.load();
    s.peakListeners = peakListeners.load();
    s.droppedFrames = dropped.load();
    s.bufferFill = (float) fifo.getNumReady() / (float) fifoFrames;
    {
        std::lock_guard<std::mutex> l (statusLock);
        s.message = statusMessage;
        s.onAirSince = onAirSince;
        s.kbps = kbps;
    }
    {
        std::lock_guard<std::mutex> l (const_cast<std::mutex&> (metaLock));
        s.lastMetadata = sentMeta;
    }
    return s;
}

bool EncoderInstance::waitInterruptible (int ms)
{
    wakeEvent.wait (ms);
    return ! threadShouldExit() && wantRunning.load();
}

//==============================================================================
void EncoderInstance::feederLoop()
{
    std::vector<juce::int16> buf (4096 * 2);
    while (accepting.load() && ! threadShouldExit())
    {
        const int ready = fifo.getNumReady();
        if (ready == 0)
        {
            dataReady.wait (50);
            continue;
        }

        const int n = juce::jmin (ready, 4096);
        int start1, size1, start2, size2;
        fifo.prepareToRead (n, start1, size1, start2, size2);
        if (size1 > 0) std::memcpy (buf.data(), fifoData + (size_t) start1 * 2, (size_t) size1 * 2 * sizeof (juce::int16));
        if (size2 > 0) std::memcpy (buf.data() + (size_t) size1 * 2, fifoData + (size_t) start2 * 2, (size_t) size2 * 2 * sizeof (juce::int16));
        fifo.finishedRead (size1 + size2);

        ChildProcessPipe* p = nullptr;
        {
            std::lock_guard<std::mutex> l (sessionLock);
            p = process.get();
        }
        if (p == nullptr || ! p->write (buf.data(), (size1 + size2) * 2 * (int) sizeof (juce::int16)))
        {
            feederFailed = true;
            return;
        }
    }
}

void EncoderInstance::run()
{
    Log::info (config.name, "Iniciando transmision hacia " + config.describeTarget());

    while (! threadShouldExit() && wantRunning.load())
    {
        formatChanged = false;
        feederFailed = false;
        const double sr = inputRate.load();
        const auto cmd = Codecs::build (config, sr, 2, ffmpegPath);
        icyMetadata = cmd.supportsIcyMetadata;

        // ---- 1. Conectar al servidor ----
        setState (State::Connecting, "Conectando a " + config.describeTarget() + "...");
        auto sock = std::make_unique<juce::StreamingSocket>();
        juce::String error;

        ServerProtocol::StreamInfo info;
        info.contentType = cmd.contentType;
        info.bitrateKbps = config.bitrateKbps;
        info.sampleRate = cmd.outputSampleRate;
        info.channels = config.channels;

        if (! ServerProtocol::connectSource (*sock, config, station, info, error))
        {
            Log::error (config.name, error);
            setState (State::Waiting, error + " - reintento en " + juce::String (config.reconnectDelaySeconds) + " s");
            if (! waitInterruptible (config.reconnectDelaySeconds * 1000)) break;
            continue;
        }

        // ---- 2. Iniciar el codificador ----
        auto proc = std::make_unique<ChildProcessPipe>();
        if (! proc->start (cmd.commandLine, error))
        {
            Log::error (config.name, error + "  Comando: " + cmd.commandLine);
            setState (State::Waiting, error);
            sock->close();
            if (! waitInterruptible (config.reconnectDelaySeconds * 1000)) break;
            continue;
        }

        {
            std::lock_guard<std::mutex> l (sessionLock);
            process = std::move (proc);
            socket = std::move (sock);
        }

        // ---- 3. Transmitir ----
        fifo.reset();
        accepting.store (true, std::memory_order_release);
        feeder = std::thread ([this] { feederLoop(); });

        setState (State::OnAir, "Al aire");
        Log::info (config.name, "Al aire: " + config.describeTarget() + "  (" + codecName (config.codec)
                                 + " " + juce::String (config.bitrateKbps) + " kbps)");
        metaForce = true;   // reenviar el titulo actual al reconectar
        kbpsLastBytes = bytesSent.load();
        kbpsLastTime = juce::Time::getMillisecondCounter();

        juce::HeapBlock<char> buf (16384);
        juce::String reason;
        bool gotData = false;
        for (;;)
        {
            if (threadShouldExit() || ! wantRunning.load()) { reason = {}; break; }

            const int n = process->read (buf, 16384);
            if (n <= 0)
            {
                if (formatChanged.load())
                    reason = "Cambio el formato de entrada, reiniciando codificador";
                else if (! threadShouldExit() && wantRunning.load())
                {
                    auto tail = process->getStderrTail().trim();
                    reason = "El codificador se detuvo"
                             + (tail.isNotEmpty() ? (": " + tail.fromLastOccurrenceOf ("\n", false, false))
                                                  : juce::String (gotData ? "" : " (revisa que ffmpeg exista y soporte el codec)"));
                }
                break;
            }
            gotData = true;

            if (socket->write (buf, n) != n)
            {
                reason = "Se perdio la conexion con el servidor";
                break;
            }
            bytesSent += n;

            const auto now = juce::Time::getMillisecondCounter();
            if (now - kbpsLastTime >= 2000)
            {
                const auto b = bytesSent.load();
                std::lock_guard<std::mutex> l (statusLock);
                kbps = (double) (b - kbpsLastBytes) * 8.0 / (double) (now - kbpsLastTime);
                kbpsLastBytes = b;
                kbpsLastTime = now;
            }

            if (feederFailed.load())
            {
                reason = "El codificador dejo de aceptar audio";
                break;
            }
        }

        // ---- 4. Limpiar ----
        accepting.store (false);
        dataReady.signal();
        {
            std::lock_guard<std::mutex> l (sessionLock);
            if (process != nullptr) process->terminate();
        }
        if (feeder.joinable()) feeder.join();
        {
            std::lock_guard<std::mutex> l (sessionLock);
            if (process != nullptr) process->kill();
            process.reset();
            if (socket != nullptr) socket->close();
            socket.reset();
        }
        listeners = -1;
        {
            std::lock_guard<std::mutex> l (statusLock);
            kbps = 0;
        }

        if (threadShouldExit() || ! wantRunning.load())
            break;

        if (formatChanged.load())
        {
            Log::info (config.name, reason);
            continue;
        }

        Log::warn (config.name, reason + ". Reintento en " + juce::String (config.reconnectDelaySeconds) + " s");
        setState (State::Waiting, reason + " - reintentando...");
        if (! waitInterruptible (config.reconnectDelaySeconds * 1000)) break;
    }

    accepting = false;
    setState (State::Stopped, "Detenido");
    Log::info (config.name, "Transmision detenida");
}

//==============================================================================
void EncoderInstance::setDesiredMetadata (const juce::String& s)
{
    std::lock_guard<std::mutex> l (metaLock);
    desiredMeta = s;
}

void EncoderInstance::serviceMetadata()
{
    if (! config.sendMetadata || ! isOnAir() || ! icyMetadata)
        return;

    juce::String want;
    {
        std::lock_guard<std::mutex> l (metaLock);
        if (desiredMeta == sentMeta && ! metaForce.load())
            return;
        want = desiredMeta;
    }
    if (want.isEmpty())
        return;

    const auto now = juce::Time::getMillisecondCounter();
    if (metaRetryAt != 0 && now < metaRetryAt)
        return;

    juce::String error;
    if (ServerProtocol::updateMetadata (config, want, error))
    {
        metaForce = false;
        metaRetryAt = 0;
        lastMetaError = {};
        std::lock_guard<std::mutex> l (metaLock);
        sentMeta = want;
        Log::info (config.name, "Titulo enviado: " + want);
    }
    else
    {
        metaRetryAt = now + 10000;   // reintentar en 10 s
        if (error != lastMetaError)
            Log::warn (config.name, "No se pudo enviar el titulo: " + error);
        lastMetaError = error;
    }
}

void EncoderInstance::serviceStats()
{
    if (! isOnAir())
        return;
    auto st = ServerProtocol::queryStats (config);
    if (st.valid)
    {
        listeners = st.listeners;
        peakListeners = st.peak;
    }
}
} // namespace rosa
