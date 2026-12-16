#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <cmath>

namespace rosa
{
/**
    Interfaz comun para un eslabon de la cadena de plugins:
    VST3 (via JUCE), VST2 (host propio) o Winamp DSP (solo Windows 32 bits).
    process() siempre recibe un buffer estereo y no debe cambiar su tamano.
*/
class ChainPlugin
{
public:
    virtual ~ChainPlugin() = default;

    virtual juce::String getName() const = 0;
    virtual juce::String getFormatName() const = 0;
    virtual juce::String getPath() const = 0;

    virtual void prepare (double sampleRate, int maxBlockSize) = 0;
    virtual void release() {}
    virtual void process (juce::AudioBuffer<float>& stereo) = 0;
    virtual int getLatencySamples() const { return 0; }

    virtual bool hasEditor() const = 0;
    /** Abre (o trae al frente) la ventana del plugin. Solo desde el hilo de mensajes. */
    virtual void showEditor() = 0;
    virtual void closeEditor() {}

    virtual juce::MemoryBlock getState() = 0;
    virtual void setState (const juce::MemoryBlock&) = 0;

    std::atomic<bool> bypassed { false };

    /** Estadisticas de diagnostico (las escribe el hilo de audio, las lee la interfaz). */
    struct Stats
    {
        std::atomic<juce::int64> blocks { 0 };      // bloques procesados (sin contar bypass)
        std::atomic<juce::int64> samples { 0 };
        std::atomic<float> inSumSq { 0 }, outSumSq { 0 }, diffSumSq { 0 };
        std::atomic<int> windowSamples { 0 };
        std::atomic<juce::uint32> lastProcessMs { 0 };
    };
    Stats stats;

    /** Niveles RMS (dB) de entrada, salida y de la diferencia salida-entrada desde la ultima lectura. */
    struct Snapshot { float inDb = -100, outDb = -100, diffDb = -100; juce::int64 blocks = 0; bool active = false; };
    Snapshot takeSnapshot()
    {
        Snapshot s;
        const int n = stats.windowSamples.exchange (0);
        const float in = stats.inSumSq.exchange (0), out = stats.outSumSq.exchange (0), diff = stats.diffSumSq.exchange (0);
        s.blocks = stats.blocks.load();
        s.active = juce::Time::getMillisecondCounter() - stats.lastProcessMs.load() < 2000;
        if (n > 0)
        {
            s.inDb   = juce::Decibels::gainToDecibels (std::sqrt (in   / (float) n), -100.0f);
            s.outDb  = juce::Decibels::gainToDecibels (std::sqrt (out  / (float) n), -100.0f);
            s.diffDb = juce::Decibels::gainToDecibels (std::sqrt (diff / (float) n), -100.0f);
        }
        return s;
    }
    Snapshot lastSnapshot;   // solo hilo de mensajes
};
} // namespace rosa
