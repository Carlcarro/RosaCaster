#include "RosaLookAndFeel.h"

namespace rosa
{
RosaLookAndFeel::RosaLookAndFeel()
{
    auto scheme = juce::LookAndFeel_V4::getDarkColourScheme();
    scheme.setUIColour (ColourScheme::windowBackground, juce::Colour (0xff101010));
    scheme.setUIColour (ColourScheme::widgetBackground, juce::Colour (0xff222222));
    scheme.setUIColour (ColourScheme::menuBackground, juce::Colour (0xff1a1a1a));
    scheme.setUIColour (ColourScheme::outline, juce::Colour (0xff3a3a3a));
    scheme.setUIColour (ColourScheme::defaultText, Colours::text);
    scheme.setUIColour (ColourScheme::defaultFill, Colours::green);
    scheme.setUIColour (ColourScheme::highlightedText, juce::Colours::black);
    scheme.setUIColour (ColourScheme::highlightedFill, Colours::green);
    scheme.setUIColour (ColourScheme::menuText, Colours::text);
    setColourScheme (scheme);

    setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2a2a2a));
    setColour (juce::TextButton::buttonOnColourId, Colours::green);
    setColour (juce::TextButton::textColourOffId, Colours::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setColour (juce::ToggleButton::tickColourId, Colours::green);
    setColour (juce::Slider::thumbColourId, Colours::green);
    setColour (juce::Slider::rotarySliderFillColourId, Colours::green);
    setColour (juce::Slider::trackColourId, Colours::green.withAlpha (0.7f));
    setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff1c1c1c));
    setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff3a3a3a));
    setColour (juce::TextEditor::focusedOutlineColourId, Colours::green);
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1c1c1c));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff3a3a3a));
    setColour (juce::ListBox::backgroundColourId, juce::Colour (0xaa101010));
    setColour (juce::TabbedComponent::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TabbedButtonBar::tabOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TableHeaderComponent::backgroundColourId, juce::Colour (0xff1e1e1e));
    setColour (juce::TableHeaderComponent::textColourId, Colours::text);
    setColour (juce::GroupComponent::outlineColourId, Colours::green.withAlpha (0.6f));
    setColour (juce::GroupComponent::textColourId, Colours::green);
    setColour (juce::ResizableWindow::backgroundColourId, juce::Colour (0xff101010));
}

juce::Font RosaLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return juce::Font (juce::FontOptions (juce::jmin (16.0f, (float) h * 0.55f), juce::Font::bold));
}

void RosaLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg,
                                            bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto c = bg;
    if (down) c = c.brighter (0.2f);
    else if (highlighted) c = c.brighter (0.1f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (c.brighter (0.3f).withAlpha (0.6f));
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

int RosaLookAndFeel::getTabButtonBestWidth (juce::TabBarButton& b, int)
{
    return juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)), b.getButtonText()) + 34;
}

void RosaLookAndFeel::drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (2.0f, 3.0f);
    const bool front = b.isFrontTab();
    g.setColour (front ? Colours::green : (over ? juce::Colour (0xcc2a2a2a) : juce::Colour (0xaa1a1a1a)));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (front ? juce::Colours::black : Colours::text);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText (b.getButtonText(), r, juce::Justification::centred);
}

void RosaLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                        float start, float end, juce::Slider&)
{
    auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f;
    auto centre = bounds.getCentre();
    auto angle = start + pos * (end - start);
    const float lw = 4.0f;

    juce::Path bgArc;
    bgArc.addCentredArc (centre.x, centre.y, radius - lw, radius - lw, 0.0f, start, end, true);
    g.setColour (juce::Colour (0xff333333));
    g.strokePath (bgArc, juce::PathStrokeType (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius - lw, radius - lw, 0.0f, start, angle, true);
    g.setColour (Colours::green);
    g.strokePath (arc, juce::PathStrokeType (lw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Point<float> tip (centre.x + (radius - lw * 2.5f) * std::cos (angle - juce::MathConstants<float>::halfPi),
                            centre.y + (radius - lw * 2.5f) * std::sin (angle - juce::MathConstants<float>::halfPi));
    g.setColour (Colours::text);
    g.drawLine ({ centre, tip }, 2.0f);
}
} // namespace rosa
