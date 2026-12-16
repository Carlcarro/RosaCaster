#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace rosa
{
namespace Colours
{
    const juce::Colour green   { 0xff6cc72d };
    const juce::Colour darkGreen { 0xff2e7d12 };
    const juce::Colour red     { 0xffe0202f };
    const juce::Colour orange  { 0xfff08a1c };
    const juce::Colour panel   { 0xcc121212 };
    const juce::Colour panelLight { 0xcc1e1e1e };
    const juce::Colour text    { 0xfff2f2f2 };
    const juce::Colour dimText { 0xffb0b0b0 };
}

/** Estilo visual de RosaCaster (colores de Rosa.FM sobre fondo oscuro). */
class RosaLookAndFeel : public juce::LookAndFeel_V4
{
public:
    RosaLookAndFeel();

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& background,
                               bool highlighted, bool down) override;
    void drawTabButton (juce::TabBarButton&, juce::Graphics&, bool isMouseOver, bool isMouseDown) override;
    int getTabButtonBestWidth (juce::TabBarButton&, int tabDepth) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
};
} // namespace rosa
