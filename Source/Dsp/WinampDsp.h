#pragma once
#include "ChainPlugin.h"
#include <memory>

namespace rosa
{
/**
    Host de plugins Winamp DSP (dsp_*.dll). Estos plugins son siempre de 32 bits,
    asi que solo funcionan en la compilacion de 32 bits de RosaCaster.
*/
class WinampDspPlugin final : public ChainPlugin
{
public:
    /** Lista los modulos que contiene el dll (un dll puede traer varios). */
    static juce::StringArray listModules (const juce::File& dll, juce::String& error);
    static bool looksLikeWinampDsp (const juce::File& dll);

    static std::unique_ptr<WinampDspPlugin> load (const juce::File& dll, int moduleIndex, juce::String& error);

    ~WinampDspPlugin() override;

    juce::String getName() const override        { return name; }
    juce::String getFormatName() const override  { return "WinampDSP"; }
    juce::String getPath() const override         { return path.getFullPathName(); }
    int getModuleIndex() const                    { return moduleIndex; }

    void prepare (double sampleRate, int maxBlockSize) override;
    void process (juce::AudioBuffer<float>&) override;

    bool hasEditor() const override { return true; }
    void showEditor() override;

    // Los Winamp DSP guardan su propia configuracion (normalmente en un .ini)
    juce::MemoryBlock getState() override { return {}; }
    void setState (const juce::MemoryBlock&) override {}

private:
    WinampDspPlugin() = default;
    struct Impl;
    std::unique_ptr<Impl> impl;
    juce::File path;
    juce::String name;
    int moduleIndex = 0;
    double sampleRate = 44100.0;
    std::vector<short> pcm;
};
} // namespace rosa
