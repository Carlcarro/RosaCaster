#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace rosa
{
/** Ventana flotante para la interfaz de un plugin. Se oculta al cerrar (no se destruye). */
class PluginWindow : public juce::DocumentWindow
{
public:
    PluginWindow (const juce::String& title, juce::Component* content, bool resizable)
        : juce::DocumentWindow (title, juce::Colour (0xff1b1b1b), juce::DocumentWindow::closeButton)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (content, true);
        setResizable (resizable, false);
        centreWithSize (getWidth(), getHeight());
    }

    void closeButtonPressed() override
    {
        if (onClose) onClose();
        else setVisible (false);
    }

    std::function<void()> onClose;
};
} // namespace rosa
