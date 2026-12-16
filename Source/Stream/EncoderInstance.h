#pragma once
#include "Core/Config.h"
#include "Core/ChildProcessPipe.h"
#include "ServerProtocol.h"
#include <atomic>
#include <thread>
#include <mutex>

namespace rosa
{
/**
    Una salida de streaming: cola PCM -> proceso codificador -> servidor.

    - El hilo de audio solo copia muestras a una cola sin bloqueo (pushAudio).
    - Un hilo "alimentador" vacia la cola hacia el stdin del codificador.
    - El hilo principal del encoder lee el stdout del codificador y lo envia al servidor.
    Si cualquier parte falla, se cierra todo y se reintenta tras la espera configurada,
    sin afectar a los otros encoders ni a la captura de audio.
*/
class EncoderInstance : private juce::Thread
{
public:
    enum class State { Stopped, Connecting, OnAir, Waiting };

    struct Status
    {
        State state = State::Stopped;
        juce::String message;
        juce::int64 bytesSent = 0;
        double kbps = 0.0;
        juce::Time onAirSince;
        int listeners = -1;
        int peakListeners = -1;
        juce::int64 droppedFrames = 0;
        float bufferFill = 0.0f;
        juce::String lastMetadata;
    };

    EncoderInstance (const EncoderConfig&, const StationInfo& globalStation, const juce::String& ffmpegPath);
    ~EncoderInstance() override;

    const EncoderConfig& getConfig() const noexcept { return config; }

    /** Formato del audio que entrega el motor. Si cambia en vivo, el encoder se reinicia. */
    void setInputFormat (double sampleRate, int numChannels);

    void startStreaming();
    void stopStreaming();
    bool isStreamingRequested() const noexcept { return wantRunning.load(); }

    /** Llamado desde el hilo de audio: PCM 16 bits entrelazado. Nunca bloquea. */
    void pushAudio (const juce::int16* interleaved, int numFrames) noexcept;

    Status getStatus() const;

    // ---- usados por el hilo de servicio del motor (metadatos/estadisticas) ----
    void setDesiredMetadata (const juce::String&);
    void serviceMetadata();          // envia el titulo si cambio (bloqueante, llamar fuera de audio)
    void serviceStats();             // consulta oyentes (bloqueante)
    bool isOnAir() const noexcept { return state.load() == State::OnAir; }

private:
    void run() override;
    void feederLoop();
    void setState (State, const juce::String& message);
    bool waitInterruptible (int ms);

    const EncoderConfig config;
    StationInfo station;
    juce::String ffmpegPath;

    std::atomic<double> inputRate { 44100.0 };
    std::atomic<int> inputChannels { 2 };
    std::atomic<bool> formatChanged { false };

    std::atomic<bool> wantRunning { false };
    std::atomic<bool> accepting { false };
    std::atomic<State> state { State::Stopped };

    // Cola PCM
    juce::AbstractFifo fifo;
    juce::HeapBlock<juce::int16> fifoData;
    int fifoChannels = 2;
    juce::WaitableEvent dataReady;
    std::atomic<juce::int64> dropped { 0 };

    // Proceso y socket del ciclo actual
    std::mutex sessionLock;
    std::unique_ptr<ChildProcessPipe> process;
    std::unique_ptr<juce::StreamingSocket> socket;
    std::thread feeder;
    std::atomic<bool> feederFailed { false };

    juce::WaitableEvent wakeEvent;

    // Estado para la UI
    mutable std::mutex statusLock;
    juce::String statusMessage;
    juce::Time onAirSince;
    std::atomic<juce::int64> bytesSent { 0 };
    double kbps = 0.0;
    juce::int64 kbpsLastBytes = 0;
    juce::uint32 kbpsLastTime = 0;
    std::atomic<int> listeners { -1 }, peakListeners { -1 };
    bool icyMetadata = true;

    // Metadatos
    std::mutex metaLock;
    juce::String desiredMeta, sentMeta;
    std::atomic<bool> metaForce { false };
    juce::uint32 metaRetryAt = 0;
    juce::String lastMetaError;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EncoderInstance)
};
} // namespace rosa
