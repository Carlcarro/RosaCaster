#include "Panels.h"

namespace rosa
{
SourcePanel::SourcePanel (AppController& a) : app (a)
{
    title.setText ("Origen de la senal", juce::dontSendNotification);
    styleHeading (title);
    addAndMakeVisible (title);

    typeBox.addItem ("Capturar lo que suena en un dispositivo de reproduccion (loopback WASAPI)", 1);
    typeBox.addItem ("Tarjeta de sonido: entrada de linea, microfono o ASIO", 2);
    typeBox.addItem ("Stream de red (retransmitir / transcodificar una URL)", 3);
    typeBox.addItem ("Tono de prueba 1 kHz", 4);
    typeBox.setSelectedId ((int) app.config.source.type + 1, juce::dontSendNotification);
    typeBox.onChange = [this] { updateVisibility(); };

    form.addRow ("Tipo de fuente", typeBox);
    form.addRow ("Dispositivo", loopbackBox);
    form.addRow ("", refreshButton);
    form.addRow ("URL del stream", urlEditor);
    for (auto r : { 44100, 48000 })
        rateBox.addItem (juce::String (r) + " Hz", r);
    rateBox.setSelectedId (app.config.source.networkSampleRate, juce::dontSendNotification);
    form.addRow ("Frecuencia de trabajo", rateBox);
    addAndMakeVisible (form);

    urlEditor.setText (app.config.source.networkUrl);
    urlEditor.setTextToShowWhenEmpty ("http://servidor:8000/stream", juce::Colours::grey);
    refreshButton.onClick = [this] { refreshLoopbackDevices(); };

    loopbackHint.setText ("Consejo: si RadioBOSS reproduce por una tarjeta o cable virtual (por ejemplo VB-Cable), elige ese "
                          "dispositivo aqui para enviar solo la senal del aire.", juce::dontSendNotification);
    loopbackHint.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (loopbackHint);

    deviceSelector = std::make_unique<juce::AudioDeviceSelectorComponent> (app.engine.getDeviceManager(),
                                                                          1, 2, 0, 0, false, false, true, false);
    addChildComponent (*deviceSelector);

    applyButton.setColour (juce::TextButton::buttonColourId, Colours::darkGreen);
    applyButton.onClick = [this] { apply(); };
    addAndMakeVisible (applyButton);

    status.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (status);

    refreshLoopbackDevices();
    updateVisibility();
    startTimer (1000);
}

SourcePanel::~SourcePanel() = default;

void SourcePanel::refreshLoopbackDevices()
{
    loopbackDevices = LoopbackInput::listRenderDevices();
    loopbackBox.clear (juce::dontSendNotification);
    loopbackBox.addItem ("Dispositivo predeterminado de Windows", 1);
    int selected = 1;
    for (size_t i = 0; i < loopbackDevices.size(); ++i)
    {
        auto& d = loopbackDevices[i];
        loopbackBox.addItem (d.name + (d.isDefault ? "  (predeterminado)" : ""), (int) i + 2);
        if (d.id == app.config.source.loopbackDeviceId)
            selected = (int) i + 2;
    }
    loopbackBox.setSelectedId (selected, juce::dontSendNotification);
}

void SourcePanel::updateVisibility()
{
    const auto t = (SourceConfig::Type) (typeBox.getSelectedId() - 1);
    form.setRowVisible (loopbackBox, t == SourceConfig::Type::Loopback);
    form.setRowVisible (refreshButton, t == SourceConfig::Type::Loopback);
    form.setRowVisible (urlEditor, t == SourceConfig::Type::Network);
    form.setRowVisible (rateBox, t == SourceConfig::Type::Network);
    loopbackHint.setVisible (t == SourceConfig::Type::Loopback);
    if (t == SourceConfig::Type::Device && app.engine.getDeviceManager().getCurrentAudioDevice() == nullptr)
    {
        std::unique_ptr<juce::XmlElement> state;
        if (app.config.source.deviceStateXml.isNotEmpty())
            state = juce::parseXML (app.config.source.deviceStateXml);
        app.engine.getDeviceManager().initialise (2, 0, state.get(), true);
    }
    deviceSelector->setVisible (t == SourceConfig::Type::Device);
    resized();
}

void SourcePanel::apply()
{
    auto& s = app.config.source;
    s.type = (SourceConfig::Type) (typeBox.getSelectedId() - 1);
    const int idx = loopbackBox.getSelectedId() - 2;
    s.loopbackDeviceId = juce::isPositiveAndBelow (idx, (int) loopbackDevices.size()) ? loopbackDevices[(size_t) idx].id : juce::String();
    s.networkUrl = urlEditor.getText().trim();
    s.networkSampleRate = juce::jmax (8000, rateBox.getSelectedId());

    if (s.type == SourceConfig::Type::Device)
        if (auto xml = app.engine.getDeviceManager().createStateXml())
            s.deviceStateXml = xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());

    if (! app.applySource())
        showMessage ("No se pudo iniciar la fuente", app.lastSourceError, true);
    app.save();
}

void SourcePanel::timerCallback()
{
    auto text = "Activa: " + app.engine.getSourceDescription();
    if (app.lastSourceError.isNotEmpty())
        text = "Error: " + app.lastSourceError;
    status.setText (text, juce::dontSendNotification);
}

void SourcePanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    title.setBounds (r.removeFromTop (30));
    auto bottom = r.removeFromBottom (36);
    applyButton.setBounds (bottom.removeFromRight (180));
    status.setBounds (bottom);
    r.removeFromBottom (8);
    form.setBounds (r.removeFromTop (form.getIdealHeight()));
    if (loopbackHint.isVisible())
        loopbackHint.setBounds (r.removeFromTop (48).withTrimmedLeft (178));
    if (deviceSelector->isVisible())
        deviceSelector->setBounds (r.withTrimmedLeft (40).withTrimmedRight (40));
}
} // namespace rosa
