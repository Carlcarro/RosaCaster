#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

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
};
} // namespace rosa
