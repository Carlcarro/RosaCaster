#include "AudioEngine.h"
#include "Core/Log.h"
#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <avrt.h>
#endif

namespace rosa
{
namespace
{
    constexpr int workCapacity = 16384;

    void atomicMax (std::atomic<float>& a, float v)
    {
        auto cur = a.load();
        while (v > cur && ! a.compare_exchange_weak (cur, v)) {}
    }

    void atomicAdd (std::atomic<float>& a, float v)
    {
        auto cur = a.load();
        while (! a.compare_exchange_weak (cur, cur + v)) {}
    }
}

AudioEngine::AudioEngine() : juce::Thread ("RosaCaster servicio")
{
    work.setSize (2, workCapacity);
    pcm.resize ((size_t) workCapacity * 2);
    dsp.prepare (44100.0, dspBlockSize);
    preparedRate = 44100.0;
    startThread (juce::Thread::Priority::low);
    processThread = std::thread ([this] { processLoop(); });
}

AudioEngine::~AudioEngine()
{
    signalThreadShouldExit();
    notify();
    stopThread (8000);

    stopSource();

    processShouldExit = true;
    processEvent.signal();
    if (processThread.joinable())
        processThread.join();

    std::vector<std::shared_ptr<EncoderInstance>> old;
    {
        const juce::SpinLock::ScopedLockType sl (encodersLock);
        old.swap (encoders);
    }
    for (auto& e : old) e->stopStreaming();
    old.clear();

    cancelPendingUpdate();
    monitor.close();
    dsp.clearPlugins();
    deviceManager.closeAudioDevice();
}

//==============================================================================
bool AudioEngine::startSource (const SourceConfig& cfg, const juce::String& ffmpegPath, juce::String& error)
{
    stopSource();
    audioSeen = false;

    std::unique_ptr<AudioInput> in;
    switch (cfg.type)
    {
        case SourceConfig::Type::Device:
        {
            std::unique_ptr<juce::XmlElement> state;
            if (cfg.deviceStateXml.isNotEmpty())
                state = juce::parseXML (cfg.deviceStateXml);
            auto err = deviceManager.initialise (2, 0, state.get(), true);
            if (err.isNotEmpty())
                Log::warn ("Fuente", err);
            in = std::make_unique<DeviceInput> (deviceManager);
            break;
        }
        case SourceConfig::Type::Loopback:
            in = std::make_unique<LoopbackInput> (cfg.loopbackDeviceId);
            break;
        case SourceConfig::Type::Network:
            in = std::make_unique<NetworkInput> (cfg.networkUrl, cfg.networkSampleRate, ffmpegPath);
            break;
        case SourceConfig::Type::TestTone:
            in = std::make_unique<ToneInput> (44100.0);
            break;
    }

    if (! in->start ([this] (const float* const* c, int n, int s, double r) { onAudio (c, n, s, r); }, error))
    {
        Log::error ("Fuente", error);
        return false;
    }

    Log::info ("Fuente", "Fuente activa: " + in->describe());
    {
        const juce::ScopedLock sl (inputLock);
        input = std::move (in);
    }

    // Esperar el primer audio para preparar el DSP (y los plugins) a la frecuencia
    // real ANTES de seguir, en vez de prepararlos a 44100 y cambiarlos despues.
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        for (int i = 0; i < 60 && ! audioSeen.load(); ++i)
            juce::Thread::sleep (10);
        if (audioSeen.load())
        {
            cancelPendingUpdate();
            handleAsyncUpdate();
        }
    }
    return true;
}

void AudioEngine::stopSource()
{
    std::unique_ptr<AudioInput> old;
    {
        const juce::ScopedLock sl (inputLock);
        old = std::move (input);
    }
    if (old != nullptr)
        old->stop();
}

juce::String AudioEngine::getSourceDescription() const
{
    const juce::ScopedLock sl (inputLock);
    return input != nullptr ? input->describe() : juce::String ("Sin fuente");
}

//==============================================================================
// La fuente solo copia el audio a un colchon (FIFO) y vuelve de inmediato: asi la
// captura nunca se atrasa aunque un plugin pesado (Stereo Tool) tarde en procesar.
void AudioEngine::onAudio (const float* const* chans, int numCh, int numSamples, double rate)
{
    if (numCh <= 0 || numSamples <= 0)
        return;

    if (rate != currentRate.load())
    {
        currentRate = rate;
        triggerAsyncUpdate();
    }
    audioSeen = true;

    const float* l = chans[0];
    const float* r = numCh > 1 ? chans[1] : chans[0];

    if (inFifo.getFreeSpace() < numSamples)
    {
        fifoOverflows.fetch_add (1);   // el procesado no da abasto: se descarta este bloque
        processEvent.signal();
        return;
    }

    int s1, z1, s2, z2;
    inFifo.prepareToWrite (numSamples, s1, z1, s2, z2);
    inRing.copyFrom (0, s1, l, z1);
    inRing.copyFrom (1, s1, r, z1);
    if (z2 > 0)
    {
        inRing.copyFrom (0, s2, l + z1, z2);
        inRing.copyFrom (1, s2, r + z1, z2);
    }
    inFifo.finishedWrite (z1 + z2);
    processEvent.signal();
}

void AudioEngine::processLoop()
{
   #if JUCE_WINDOWS
    DWORD taskIndex = 0;
    HANDLE task = AvSetMmThreadCharacteristicsW (L"Pro Audio", &taskIndex);
   #endif

    while (! processShouldExit.load())
    {
        processEvent.wait (20);

        while (! processShouldExit.load())
        {
            const int ready = inFifo.getNumReady();
            if (ready <= 0)
                break;

            const int n = juce::jmin (ready, processChunk);
            int s1, z1, s2, z2;
            inFifo.prepareToRead (n, s1, z1, s2, z2);
            work.copyFrom (0, 0, inRing, 0, s1, z1);
            work.copyFrom (1, 0, inRing, 1, s1, z1);
            if (z2 > 0)
            {
                work.copyFrom (0, z1, inRing, 0, s2, z2);
                work.copyFrom (1, z1, inRing, 1, s2, z2);
            }
            inFifo.finishedRead (z1 + z2);

            processBlock (z1 + z2, currentRate.load());
        }
    }

   #if JUCE_WINDOWS
    if (task != nullptr)
        AvRevertMmThreadCharacteristics (task);
   #endif
}

void AudioEngine::processBlock (int numSamples, double rate)
{
    const bool dspReady = preparedRate.load() == rate;

    {
        const int n = numSamples;

        juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), 2, n);
        if (dspReady)
            dsp.process (view);

        // Medidores
        const auto* l = view.getReadPointer (0);
        const auto* r = view.getReadPointer (1);
        monitor.push (l, r, n, rate);
        float pl = 0, pr = 0, sl = 0, sr = 0;
        for (int i = 0; i < n; ++i)
        {
            pl = juce::jmax (pl, std::abs (l[i]));
            pr = juce::jmax (pr, std::abs (r[i]));
            sl += l[i] * l[i];
            sr += r[i] * r[i];
        }
        atomicMax (peakL, pl);
        atomicMax (peakR, pr);
        atomicAdd (sumSqL, sl);
        atomicAdd (sumSqR, sr);
        rmsCount += n;
        if (juce::jmax (pl, pr) > 0.001f) // -60 dBFS
            lastSoundMs = (juce::int64) juce::Time::getMillisecondCounterHiRes();

        // A PCM 16 bits entrelazado
        for (int i = 0; i < n; ++i)
        {
            pcm[(size_t) i * 2]     = (juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (l[i] * 32767.0f));
            pcm[(size_t) i * 2 + 1] = (juce::int16) juce::jlimit (-32768, 32767, juce::roundToInt (r[i] * 32767.0f));
        }

        const juce::SpinLock::ScopedLockType lock (encodersLock);
        for (auto& e : encoders)
            e->pushAudio (pcm.data(), n);
    }
}

void AudioEngine::handleAsyncUpdate()
{
    const double rate = currentRate.load();
    // Tamano de bloque FIJO: la cadena divide los bloques grandes, asi los plugins
    // se preparan una sola vez y no se reinician en plena transmision.
    if (rate != preparedRate.load())
    {
        dsp.prepare (rate, dspBlockSize);
        preparedRate = rate;
        Log::info ("DSP", "Procesando a " + juce::String (rate, 0) + " Hz (bloque " + juce::String (dsp.getMaxBlockSize()) + ")");
    }

    std::vector<std::shared_ptr<EncoderInstance>> copy;
    {
        const juce::SpinLock::ScopedLockType sl (encodersLock);
        copy = encoders;
    }
    for (auto& e : copy)
        e->setInputFormat (rate, 2);
}

//==============================================================================
void AudioEngine::setEncoders (const std::vector<EncoderConfig>& configs, const StationInfo& station, const juce::String& ffmpeg)
{
    std::vector<std::shared_ptr<EncoderInstance>> current;
    {
        const juce::SpinLock::ScopedLockType sl (encodersLock);
        current = encoders;
    }

    std::vector<std::shared_ptr<EncoderInstance>> next;
    std::vector<std::shared_ptr<EncoderInstance>> removed;

    auto sameConfig = [] (const EncoderConfig& a, const EncoderConfig& b)
    {
        return a.toXml()->isEquivalentTo (b.toXml().get(), false);
    };

    juce::String title = getCurrentTitle();

    for (auto& c : configs)
    {
        std::shared_ptr<EncoderInstance> reuse;
        for (auto& e : current)
            if (e->getConfig().id == c.id && sameConfig (e->getConfig(), c))
                reuse = e;

        if (reuse != nullptr)
        {
            next.push_back (reuse);
            continue;
        }

        auto inst = std::make_shared<EncoderInstance> (c, station, ffmpeg);
        inst->setInputFormat (currentRate.load(), 2);
        inst->setDesiredMetadata (title);

        // Si la version anterior estaba transmitiendo, la nueva tambien
        for (auto& e : current)
            if (e->getConfig().id == c.id && e->isStreamingRequested() && c.enabled)
                inst->startStreaming();

        next.push_back (inst);
    }

    for (auto& e : current)
        if (std::find (next.begin(), next.end(), e) == next.end())
            removed.push_back (e);

    {
        const juce::SpinLock::ScopedLockType sl (encodersLock);
        encoders = next;
    }

    for (auto& e : removed)
        e->stopStreaming();
}

void AudioEngine::startStreaming (const juce::String& id)
{
    std::vector<std::shared_ptr<EncoderInstance>> copy;
    {
        const juce::SpinLock::ScopedLockType sl (encodersLock);
        copy = encoders;
    }
    for (auto& e : copy)
        if ((id.isEmpty() && e->getConfig().enabled) || e->getConfig().id == id)
            e->startStreaming();
}

void AudioEngine::stopStreaming (const juce::String& id)
{
    std::vector<std::shared_ptr<EncoderInstance>> copy;
    {
        const juce::SpinLock::ScopedLockType sl (encodersLock);
        copy = encoders;
    }
    for (auto& e : copy)
        if (id.isEmpty() || e->getConfig().id == id)
            e->stopStreaming();
}

bool AudioEngine::isAnyStreaming() const
{
    const juce::SpinLock::ScopedLockType sl (const_cast<juce::SpinLock&> (encodersLock));
    for (auto& e : encoders)
        if (e->isStreamingRequested())
            return true;
    return false;
}

std::vector<AudioEngine::EncoderView> AudioEngine::getEncoderViews() const
{
    std::vector<std::shared_ptr<EncoderInstance>> copy;
    {
        const juce::SpinLock::ScopedLockType sl (const_cast<juce::SpinLock&> (encodersLock));
        copy = encoders;
    }
    std::vector<EncoderView> v;
    for (auto& e : copy)
        v.push_back ({ e->getConfig(), e->getStatus() });
    return v;
}

//==============================================================================
AudioEngine::Levels AudioEngine::getAndResetLevels()
{
    Levels lv;
    lv.peakL = peakL.exchange (0.0f);
    lv.peakR = peakR.exchange (0.0f);
    const int n = rmsCount.exchange (0);
    const float sl = sumSqL.exchange (0.0f), sr = sumSqR.exchange (0.0f);
    if (n > 0)
    {
        lv.rmsL = std::sqrt (sl / (float) n);
        lv.rmsR = std::sqrt (sr / (float) n);
    }
    return lv;
}

juce::int64 AudioEngine::getSilentMs() const
{
    const auto last = lastSoundMs.load();
    if (last == 0) return 0;
    return (juce::int64) juce::Time::getMillisecondCounterHiRes() - last;
}

//==============================================================================
void AudioEngine::setMetadataConfig (const MetadataConfig& c)
{
    {
        std::lock_guard<std::mutex> l (metaLock);
        metaConfig = c;
        metaConfigChanged = true;
    }
    notify();
}

void AudioEngine::pushTitleNow (const juce::String& t)
{
    {
        std::lock_guard<std::mutex> l (metaLock);
        forcedTitle = t;
        currentTitle = t;
    }
    notify();
}

juce::String AudioEngine::getCurrentTitle() const
{
    std::lock_guard<std::mutex> l (metaLock);
    return currentTitle;
}

void AudioEngine::run()
{
    juce::uint32 lastMetaPoll = 0, lastStats = 0;
    int pollMs = 2000;
    juce::String lastRead, lastReaderError;

    while (! threadShouldExit())
    {
        const auto now = juce::Time::getMillisecondCounter();

        // ---- Leer la fuente de metadatos ----
        if (metaConfigChanged.exchange (false))
        {
            std::lock_guard<std::mutex> l (metaLock);
            metaReader = std::make_unique<MetadataReader> (metaConfig);
            pollMs = metaConfig.pollMs;
            lastMetaPoll = 0;
            lastRead = {};
        }

        juce::String forced;
        {
            std::lock_guard<std::mutex> l (metaLock);
            forced.swapWith (forcedTitle);
        }

        if (forced.isEmpty() && metaReader != nullptr && now - lastMetaPoll >= (juce::uint32) pollMs)
        {
            lastMetaPoll = now;
            auto t = metaReader->read();
            auto err = metaReader->getLastError();
            if (err.isNotEmpty() && err != lastReaderError)
                Log::warn ("Metadatos", err);
            lastReaderError = err;

            if (t != lastRead)
            {
                lastRead = t;
                if (t.isNotEmpty())
                {
                    std::lock_guard<std::mutex> l (metaLock);
                    currentTitle = t;
                }
            }
        }

        // ---- Repartir el titulo a los encoders y enviarlo ----
        std::vector<std::shared_ptr<EncoderInstance>> copy;
        {
            const juce::SpinLock::ScopedLockType sl (encodersLock);
            copy = encoders;
        }
        const auto title = getCurrentTitle();
        for (auto& e : copy)
        {
            e->setDesiredMetadata (title);
            e->serviceMetadata();
        }

        // ---- Estadisticas de oyentes cada 15 s ----
        if (now - lastStats >= 15000)
        {
            lastStats = now;
            for (auto& e : copy)
                e->serviceStats();
        }

        wait (250);
    }
}
} // namespace rosa
