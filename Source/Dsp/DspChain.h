#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "ChainPlugin.h"
#include "Core/Config.h"
#include <vector>
#include <memory>

namespace rosa
{
/**
    Bus maestro DSP en serie:
        ganancia de entrada -> EQ -> compresor -> plugins (de arriba hacia abajo)
        -> ganancia de salida -> limitador
    (con la opcion "plugins primero" los plugins van antes del EQ/compresor).

    process() se llama desde el hilo de audio. Agregar, quitar o mover plugins se hace
    desde el hilo de mensajes con un bloqueo muy corto.
*/
class DspChain
{
public:
    DspChain();
    ~DspChain();

    /** Prepara todo para una frecuencia y tamano de bloque. Llamar desde el hilo de mensajes. */
    void prepare (double sampleRate, int maxBlockSize);
    double getSampleRate() const noexcept { return sampleRate; }
    int getMaxBlockSize() const noexcept { return maxBlock; }

    /** Actualiza EQ/compresor/ganancias (no toca la lista de plugins). */
    void setNativeConfig (const DspConfig&);

    void process (juce::AudioBuffer<float>& stereo);

    // ---- plugins (hilo de mensajes) ----
    int getNumPlugins() const;
    ChainPlugin* getPlugin (int index) const;
    void addPlugin (std::unique_ptr<ChainPlugin>);
    void removePlugin (int index);
    void movePlugin (int from, int to);
    void clearPlugins();
    int getTotalLatencySamples() const;

    /** Crea un plugin a partir de su entrada guardada (formato, ruta, estado). */
    std::unique_ptr<ChainPlugin> createPlugin (const PluginEntry&, juce::String& error);

    /** Detecta el formato de un archivo elegido por el usuario y lo carga. */
    std::unique_ptr<ChainPlugin> loadPluginFile (const juce::File&, int winampModule, juce::String& error);

    /** Estado actual de todos los plugins para guardarlo en la configuracion. */
    std::vector<PluginEntry> capturePluginEntries() const;

    /** Restaura la lista de plugins desde la configuracion. Devuelve los errores (si hubo). */
    juce::StringArray restorePlugins (const std::vector<PluginEntry>&);

private:
    void processChunk (juce::AudioBuffer<float>&, int start, int num);
    void processNative (juce::dsp::AudioBlock<float>&);
    void processPlugins (juce::AudioBuffer<float>&);
    void updateEqCoefficients();

    juce::AudioPluginFormatManager formatManager;

    mutable juce::CriticalSection lock;
    std::vector<std::unique_ptr<ChainPlugin>> plugins;

    double sampleRate = 44100.0;
    int maxBlock = 1024;
    bool prepared = false;

    DspConfig config;
    juce::dsp::ProcessSpec spec { 44100.0, 1024, 2 };

    juce::SmoothedValue<float> inGain { 1.0f }, outGain { 1.0f }, makeupGain { 1.0f };
    std::array<std::array<juce::dsp::IIR::Filter<float>, 5>, 2> eq;
    juce::dsp::Compressor<float> compressor;
    // Limitador de picos propio (sin ganancia de compensacion)
    float limiterGain = 1.0f, limiterCeiling = 0.89f, limiterReleaseCoef = 0.0005f;
    void processLimiter (juce::dsp::AudioBlock<float>&);
    juce::AudioBuffer<float> chunkBuffer;
    juce::AudioBuffer<float> diagIn;   // copia para medir el efecto de cada plugin
};
} // namespace rosa
