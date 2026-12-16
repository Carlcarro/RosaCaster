#pragma once
#include "Panels.h"

namespace rosa
{
/** Medidor estereo vertical (pico + RMS) con retencion de pico. */
class LevelMeter : public juce::Component
{
public:
    void setLevels (const AudioEngine::Levels&);
    void paint (juce::Graphics&) override;

private:
    float peak[2] {}, rms[2] {}, hold[2] {};
    int holdCount[2] {};
};

//==============================================================================
class MainComponent : public juce::Component, private juce::Timer
{
public:
    explicit MainComponent (AppController&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void()> onOptionsChanged;

private:
    void timerCallback() override;
    void toggleStreaming();

    AppController& app;
    RosaLookAndFeel lnf;
    juce::Image background, logo;

    juce::Label statusLabel, titleLabel, listenersLabel, clockLabel, footer;
    juce::TextButton streamButton;
    LevelMeter meter;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };

    int tickCount = 0;
    bool silenceWarned = false;
};
} // namespace rosa
