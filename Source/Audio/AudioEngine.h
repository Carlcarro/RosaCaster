#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_events/juce_events.h>
#include "Core/Config.h"
#include "Sources.h"
#include "Monitor.h"
#include "Dsp/DspChain.h"
#include "Stream/EncoderInstance.h"
#include "Stream/MetadataReader.h"
#include <memory>
#include <vector>
#include <thread>

namespace rosa
{
/**
    Motor principal:
        Fuente -> DSP (EQ, compresor, plugins, limitador) -> PCM 16 bits -> N encoders
    mas un hilo de servicio para metadatos y estadisticas.
*/
class AudioEngine : private juce::AsyncUpdater,
                    private juce::Thread
{
public:
    AudioEngine();
    ~AudioEngine() override;

    juce::AudioDeviceManager& getDeviceManager() noexcept { return deviceManager; }
    DspChain& getDsp() noexcept { return dsp; }
    MonitorOutput& getMonitor() noexcept { return monitor; }

    /** true si la fuente esta procesando el audio con la cadena DSP (frecuencia preparada). */
    bool isDspActive() const noexcept { return preparedRate.load() == currentRate.load(); }

    // ---- Fuente ----
    /** (Re)inicia la fuente segun la configuracion. Devuelve false y error si falla. */
    bool startSource (const SourceConfig&, const juce::String& ffmpegPath, juce::String& error);
    void stopSource();
    juce::String getSourceDescription() const;
    double getSampleRate() const noexcept { return currentRate.load(); }

    // ---- Encoders ----
    void setEncoders (const std::vector<EncoderConfig>&, const StationInfo&, const juce::String& ffmpegPath);
    void startStreaming (const juce::String& encoderId = {});   // vacio = todos los habilitados
    void stopStreaming (const juce::String& encoderId = {});
    bool isAnyStreaming() const;

    struct EncoderView
    {
        EncoderConfig config;
        EncoderInstance::Status status;
    };
    std::vector<EncoderView> getEncoderViews() const;

    // ---- Metadatos ----
    void setMetadataConfig (const MetadataConfig&);
    /** Fuerza un titulo manual inmediato (ademas de la fuente configurada). */
    void pushTitleNow (const juce::String&);
    juce::String getCurrentTitle() const;

    // ---- Medidores ----
    struct Levels { float peakL = 0, peakR = 0, rmsL = 0, rmsR = 0; };
    Levels getAndResetLevels();
    juce::int64 getSilentMs() const;

private:
    void onAudio (const float* const* chans, int numCh, int numSamples, double sampleRate);
    void processLoop();                               // hilo de procesado (DSP + encoders)
    void processBlock (int numSamples, double rate);  // procesa 'work'

public:
    /** Veces que el colchon de entrada se lleno (el procesado no dio abasto). Se reinicia al leer. */
    int takeFifoOverflows() noexcept { return fifoOverflows.exchange (0); }
    /** Ocupacion actual del colchon de entrada, en ms. */
    double getFifoMs() const noexcept { return inFifo.getNumReady() * 1000.0 / juce::jmax (1.0, currentRate.load()); }

private:
    void handleAsyncUpdate() override;   // re-preparar DSP al cambiar la frecuencia
    void run() override;                 // hilo de servicio (metadatos/estadisticas)

    juce::AudioDeviceManager deviceManager;
    DspChain dsp;
    MonitorOutput monitor;
    std::unique_ptr<AudioInput> input;
    mutable juce::CriticalSection inputLock;

    std::atomic<double> currentRate { 44100.0 };
    std::atomic<double> preparedRate { 0.0 };
    std::atomic<bool> audioSeen { false };

    // Colchon entre la fuente y el procesado (~3 s a 48 kHz)
    juce::AbstractFifo inFifo { 1 << 17 };
    juce::AudioBuffer<float> inRing { 2, 1 << 17 };
    juce::WaitableEvent processEvent;
    std::atomic<bool> processShouldExit { false };
    std::atomic<int> fifoOverflows { 0 };
    std::thread processThread;
    static constexpr int processChunk = 1024;
    static constexpr int dspBlockSize = 2048;

    juce::AudioBuffer<float> work;
    std::vector<juce::int16> pcm;

    juce::SpinLock encodersLock;
    std::vector<std::shared_ptr<EncoderInstance>> encoders;

    // Medidores
    std::atomic<float> peakL { 0 }, peakR { 0 }, sumSqL { 0 }, sumSqR { 0 };
    std::atomic<int> rmsCount { 0 };
    std::atomic<juce::int64> lastSoundMs { 0 };

    // Metadatos
    mutable std::mutex metaLock;
    MetadataConfig metaConfig;
    std::unique_ptr<MetadataReader> metaReader;
    juce::String currentTitle, forcedTitle;
    std::atomic<bool> metaConfigChanged { false };
};
} // namespace rosa
