#include "Panels.h"

namespace rosa
{
OptionsPanel::OptionsPanel (AppController& a, std::function<void()> applied) : app (a), onApplied (std::move (applied))
{
    const auto& st = app.config.station;
    const auto& o = app.config.options;

    form.addHeading ("Datos de la emisora (se envian al servidor)");
    form.addRow ("Nombre", stationName);
    form.addRow ("Genero", genre);
    form.addRow ("Sitio web", website);
    form.addRow ("Descripcion", description);
    form.addRow ("", isPublic);
    form.addHeading ("Codificador");
    form.addRow ("Ruta de ffmpeg", ffmpegPath);
    form.addRow ("", browseButton);
    form.addRow ("", testButton);
    form.addHeading ("Funcionamiento 24/7");
    form.addRow ("", startWithWindows);
    form.addRow ("", autoStream);
    form.addRow ("", restartOnCrash);
    form.addRow ("", preventSleep);
    form.addRow ("", askOnClose);
    form.addRow ("", tray);
    form.addRow ("Instancia", instanceLabel);
    form.addRow ("", openFolderButton);

    viewport.setViewedComponent (&form, false);
    viewport.setScrollBarsShown (true, false);
    addAndMakeVisible (viewport);

    stationName.setText (st.name);
    genre.setText (st.genre);
    website.setText (st.url);
    description.setText (st.description);
    isPublic.setToggleState (st.isPublic, juce::dontSendNotification);
    ffmpegPath.setText (o.ffmpegPath);
    ffmpegPath.setTextToShowWhenEmpty ("Automatico: ffmpeg.exe junto a RosaCaster.exe o en el PATH", juce::Colours::grey);
    startWithWindows.setToggleState (o.startWithWindows, juce::dontSendNotification);
    autoStream.setToggleState (o.startStreamingOnLaunch, juce::dontSendNotification);
    restartOnCrash.setToggleState (o.restartOnCrash, juce::dontSendNotification);
    preventSleep.setToggleState (o.preventSleep, juce::dontSendNotification);
    askOnClose.setToggleState (o.askOnClose, juce::dontSendNotification);
    tray.setToggleState (o.minimizeToTray, juce::dontSendNotification);
    instanceLabel.setText (app.instanceName + "   (para otra instancia: RosaCaster.exe --instance=Nombre)", juce::dontSendNotification);
    instanceLabel.setColour (juce::Label::textColourId, Colours::dimText);

    browseButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Ubicar ffmpeg", juce::File(), "*.exe;ffmpeg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult() != juce::File())
                ffmpegPath.setText (fc.getResult().getFullPathName());
        });
    };

    testButton.onClick = [this]
    {
        auto exe = Codecs::findFfmpeg (ffmpegPath.getText().trim());
        juce::ChildProcess p;
        juce::StringArray args { exe, "-hide_banner", "-encoders" };
        if (! p.start (args))
        {
            showMessage ("ffmpeg", "No se encontro ffmpeg en: " + exe, true);
            return;
        }
        auto out = p.readAllProcessOutput();
        juce::StringArray found;
        for (auto c : { "libmp3lame", " aac ", "libfdk_aac", "libvorbis", "libopus", " flac " })
            if (out.contains (c)) found.add (juce::String (c).trim());
        showMessage ("ffmpeg encontrado", exe + "\n\nCodificadores disponibles: " + found.joinIntoString (", ")
                     + (out.contains ("libfdk_aac") ? "" : "\n(Sin libfdk_aac: AAC+ no disponible, usa AAC-LC)"));
    };

    openFolderButton.onClick = [this] { app.configFile.getParentDirectory().startAsProcess(); };

    applyButton.setColour (juce::TextButton::buttonColourId, Colours::darkGreen);
    applyButton.onClick = [this] { apply(); };
    addAndMakeVisible (applyButton);
}

void OptionsPanel::apply()
{
    auto& st = app.config.station;
    st.name = stationName.getText();
    st.genre = genre.getText();
    st.url = website.getText();
    st.description = description.getText();
    st.isPublic = isPublic.getToggleState();

    auto& o = app.config.options;
    o.ffmpegPath = ffmpegPath.getText().trim();
    o.startWithWindows = startWithWindows.getToggleState();
    o.startStreamingOnLaunch = autoStream.getToggleState();
    o.restartOnCrash = restartOnCrash.getToggleState();
    o.preventSleep = preventSleep.getToggleState();
    o.askOnClose = askOnClose.getToggleState();
    o.minimizeToTray = tray.getToggleState();

    app.applyEncoders();   // los datos de la emisora se usan al (re)conectar
    app.save();
    if (onApplied) onApplied();
    showMessage ("Opciones", "Opciones guardadas. Los datos de la emisora se aplican en la proxima conexion de cada encoder.");
}

void OptionsPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    auto bottom = r.removeFromBottom (36);
    applyButton.setBounds (bottom.removeFromRight (180));
    r.removeFromBottom (8);
    viewport.setBounds (r);
    form.setSize (r.getWidth() - viewport.getScrollBarThickness() - 4, form.getIdealHeight());
}

//==============================================================================
LogPanel::LogPanel()
{
    text.setMultiLine (true);
    text.setReadOnly (true);
    text.setScrollbarsShown (true);
    text.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain));
    text.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xcc0c0c0c));
    addAndMakeVisible (text);
    clearButton.onClick = [this] { text.clear(); };
    addAndMakeVisible (clearButton);
    startTimer (500);
}

void LogPanel::timerCallback()
{
    auto entries = Log::getEntriesSince (lastIndex);
    if (entries.isEmpty()) return;
    for (auto& e : entries)
    {
        text.moveCaretToEnd();
        text.setColour (juce::TextEditor::textColourId,
                        e.level == Log::Level::Error ? Colours::red : e.level == Log::Level::Warning ? Colours::orange : Colours::text);
        text.insertTextAtCaret (e.time.formatted ("%H:%M:%S") + "  " + e.source + ": " + e.text + "\n");
    }
    if (text.getTotalNumChars() > 200000)
        text.setText (text.getText().getLastCharacters (100000));
    text.moveCaretToEnd();
}

void LogPanel::resized()
{
    auto r = getLocalBounds().reduced (12);
    clearButton.setBounds (r.removeFromBottom (30).removeFromRight (110));
    r.removeFromBottom (6);
    text.setBounds (r);
}
} // namespace rosa
