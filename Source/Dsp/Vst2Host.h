#pragma once
#include "ChainPlugin.h"
#include "Vst2Abi.h"
#include <memory>

namespace rosa
{
class PluginWindow;

/**
    Host propio para efectos VST 2.x (.dll). Permite usar procesadores como
    Stereo Tool, Orban/Omnia en formato VST2 y similares sin depender del SDK VST2.
    La arquitectura (32/64 bits) del .dll debe coincidir con la de RosaCaster.
*/
class Vst2Plugin final : public ChainPlugin
{
public:
    /** Carga el .dll. Devuelve nullptr y llena 'error' si no es un VST2 valido. */
    static std::unique_ptr<Vst2Plugin> load (const juce::File& dll, juce::String& error);

    /** true si el archivo exporta el punto de entrada de VST2. */
    static bool looksLikeVst2 (const juce::File& dll);

    ~Vst2Plugin() override;

    juce::String getName() const override        { return name; }
    juce::String getFormatName() const override  { return "VST2"; }
    juce::String getPath() const override         { return path.getFullPathName(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void release() override;
    void process (juce::AudioBuffer<float>&) override;
    int getLatencySamples() const override { return effect != nullptr ? effect->initialDelay : 0; }

    bool hasEditor() const override;
    void showEditor() override;
    void closeEditor() override;

    juce::MemoryBlock getState() override;
    void setState (const juce::MemoryBlock&) override;

    // Usado por la ventana del editor
    intptr_t dispatch (int32_t opcode, int32_t index = 0, intptr_t value = 0, void* ptr = nullptr, float opt = 0.0f);
    void onEditorResize (int w, int h);

private:
    Vst2Plugin() = default;
    static intptr_t ROSA_VSTCALL hostCallback (vst2::Effect*, int32_t opcode, int32_t index, intptr_t value, void* ptr, float opt);
    intptr_t handleHostCallback (int32_t opcode, int32_t index, intptr_t value, void* ptr, float opt);

    juce::File path;
    juce::DynamicLibrary library;
    vst2::Effect* effect = nullptr;
    juce::String name;

    double sampleRate = 44100.0;
    int blockSize = 1024;
    bool active = false;
    vst2::TimeInfo timeInfo {};

    juce::AudioBuffer<float> inBuf, outBuf;
    juce::HeapBlock<float*> inPtrs, outPtrs;

    std::unique_ptr<PluginWindow> window;
    class EditorComponent;
    EditorComponent* editorComponent = nullptr;
};
} // namespace rosa
