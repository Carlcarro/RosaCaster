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
    form.addRow ("Escuchar (monitor)", monitorBox);
    addAndMakeVisible (form);

    monitorBox.onChange = [this] { applyMonitorChoice(); };
    monitorHint.setText ("El monitor reproduce lo mismo que sale al servidor (con DSP y plugins), sin el retardo del stream. "
                         "Elija una salida distinta a la que captura el loopback para no crear eco.", juce::dontSendNotification);
    monitorHint.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (monitorHint);

    urlEditor.setText (app.config.source.networkUrl);
    urlEditor.setTextToShowWhenEmpty ("http://servidor:8000/stream", juce::Colours::grey);
    refreshButton.onClick = [this] { refreshLoopbackDevices(); refreshMonitorDevices(); };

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
    refreshMonitorDevices();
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

void SourcePanel::refreshMonitorDevices()
{
    monitorDevices = MonitorOutput::listOutputDevices();
    monitorBox.clear (juce::dontSendNotification);
    monitorBox.addItem ("Apagado", 1);
    int selected = 1;
    for (int i = 0; i < monitorDevices.size(); ++i)
    {
        monitorBox.addItem (monitorDevices[i], i + 2);
        if (monitorDevices[i] == app.config.source.monitorDeviceName)
            selected = i + 2;
    }
    if (selected == 1 && app.config.source.monitorDeviceName.isNotEmpty())
    {
        // La salida guardada no esta conectada ahora: se muestra igual para no perderla.
        monitorBox.addItem (app.config.source.monitorDeviceName + "  (no disponible)", 1000);
        selected = 1000;
    }
    monitorBox.setSelectedId (selected, juce::dontSendNotification);
}

bool SourcePanel::monitorWouldFeedBack (const juce::String& monitorName) const
{
    if (app.config.source.type != SourceConfig::Type::Loopback || monitorName.isEmpty())
        return false;

    for (auto& d : loopbackDevices)
    {
        const bool captured = app.config.source.loopbackDeviceId.isEmpty() ? d.isDefault
                                                                          : d.id == app.config.source.loopbackDeviceId;
        if (captured && (d.name == monitorName || d.name.containsIgnoreCase (monitorName) || monitorName.containsIgnoreCase (d.name)))
            return true;
    }
    return false;
}

void SourcePanel::applyMonitorChoice()
{
    const int id = monitorBox.getSelectedId();
    if (id == 1000)
        return;   // dispositivo guardado pero desconectado: no tocar

    const juce::String name = id >= 2 ? monitorDevices[id - 2] : juce::String();

    if (monitorWouldFeedBack (name))
    {
        showMessage ("Monitor",
                     "\"" + name + "\" es la misma salida que se esta capturando con el loopback.\n\n"
                     "Si escucha ahi, el audio procesado vuelve a entrar y se produce eco. "
                     "Elija otra salida (por ejemplo audifonos USB) o haga que RadioBOSS reproduzca por un cable virtual.",
                     true);
        refreshMonitorDevices();
        return;
    }

    app.config.source.monitorDeviceName = name;
    if (! app.applyMonitor())
        showMessage ("Monitor", "No se pudo abrir la salida:\n" + app.lastMonitorError, true);
    app.save();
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

    if (monitorWouldFeedBack (s.monitorDeviceName))
    {
        Log::warn ("Monitor", "Monitor apagado: era la misma salida que captura el loopback");
        s.monitorDeviceName = {};
        app.applyMonitor();
        refreshMonitorDevices();
    }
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
    monitorHint.setBounds (r.removeFromTop (40).withTrimmedLeft (178));
    if (loopbackHint.isVisible())
        loopbackHint.setBounds (r.removeFromTop (48).withTrimmedLeft (178));
    if (deviceSelector->isVisible())
        deviceSelector->setBounds (r.withTrimmedLeft (40).withTrimmedRight (40));
}
} // namespace rosa
