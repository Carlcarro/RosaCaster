#include "Panels.h"
#include "Core/Backup.h"

namespace rosa
{
OptionsPanel::OptionsPanel (AppController& a, std::function<void()> applied) : app (a), onApplied (std::move (applied))
{
    const auto& st = app.config.station;
    const auto& o = app.config.options;

    form.addHeading ("Respaldo de la configuracion");
    form.addRow ("", exportButton);
    form.addRow ("", importButton);
    form.addRow ("", backupHint);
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

    exportButton.onClick = [this] { exportBackup(); };
    importButton.onClick = [this] { importBackup(); };
    backupHint.setText ("Guarda en un .zip la fuente, el DSP, los plugins con sus ajustes, los encoders, los metadatos y el programador.",
                        juce::dontSendNotification);
    backupHint.setColour (juce::Label::textColourId, Colours::dimText);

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

void OptionsPanel::exportBackup()
{
    app.save();   // incluir el estado actual de los plugins
    const auto start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                           .getChildFile (Backup::suggestedFileName (app.instanceName));
    chooser = std::make_unique<juce::FileChooser> ("Guardar respaldo de RosaCaster", start, "*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto dest = fc.getResult();
        if (dest == juce::File())
            return;
        if (! dest.hasFileExtension (".zip"))
            dest = dest.withFileExtension (".zip");

        juce::String err;
        if (Backup::createZip (app.configFile, app.instanceName, dest, err))
        {
            Log::info ("Respaldo", "Respaldo guardado en " + dest.getFullPathName());
            showMessage ("Respaldo guardado", "Se guardo el respaldo en:\n" + dest.getFullPathName()
                         + "\n\nIncluye las contrasenas de los servidores: guardelo en un lugar seguro.");
        }
        else
        {
            Log::error ("Respaldo", err);
            showMessage ("Respaldo", err, true);
        }
    });
}

void OptionsPanel::importBackup()
{
    chooser = std::make_unique<juce::FileChooser> ("Abrir respaldo de RosaCaster",
                                                   juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.zip");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
    {
        const auto zip = fc.getResult();
        if (zip == juce::File())
            return;

        juce::String err;
        if (Backup::readConfigFromZip (zip, err) == nullptr)
        {
            showMessage ("Importar respaldo", err, true);
            return;
        }

        auto opts = juce::MessageBoxOptions()
                        .withIconType (juce::MessageBoxIconType::QuestionIcon)
                        .withTitle ("Importar respaldo")
                        .withMessage ("Se reemplazara toda la configuracion de la instancia \"" + app.instanceName + "\" con:\n"
                                      + zip.getFileName() + "\n\n"
                                      "Antes se guarda automaticamente una copia de la configuracion actual en la carpeta de configuracion.\n"
                                      "Si esta transmitiendo, la transmision se detiene y RosaCaster se reinicia.")
                        .withButton ("Importar y reiniciar", 1)
                        .withButton ("Cancelar", 0);
        juce::AlertWindow::showAsync (opts, [this, zip] (int r) { if (r == 1) restoreFromZip (zip); });
    });
}

void OptionsPanel::restoreFromZip (const juce::File& zip)
{
    juce::String err;
    auto xml = Backup::readConfigFromZip (zip, err);
    if (xml == nullptr)
    {
        showMessage ("Importar respaldo", err, true);
        return;
    }

    // Copia de seguridad automatica de lo actual
    app.save();
    const auto safety = app.configFile.getParentDirectory()
                            .getChildFile ("antes-de-importar-" + Backup::suggestedFileName (app.instanceName));
    if (! Backup::createZip (app.configFile, app.instanceName, safety, err))
    {
        showMessage ("Importar respaldo", "No se pudo guardar la copia de la configuracion actual, no se importo nada.\n\n" + err, true);
        return;
    }

    // Mantener el nombre de instancia de esta copia del programa
    if (auto* o = xml->getChildByName ("OPTIONS"))
        o->setAttribute ("instanceName", app.instanceName);

    juce::TemporaryFile tmp (app.configFile);
    if (! xml->writeTo (tmp.getFile()) || ! tmp.overwriteTargetFileWithTemporary())
    {
        showMessage ("Importar respaldo", "No se pudo escribir " + app.configFile.getFullPathName(), true);
        return;
    }

    Log::info ("Respaldo", "Configuracion importada desde " + zip.getFullPathName() + " (copia anterior: " + safety.getFileName() + ")");
    app.saveBlocked = true;
    app.engine.stopStreaming();

    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    if (! exe.startAsProcess ("--instance=\"" + app.instanceName + "\" --restarted"))
    {
        showMessage ("Importar respaldo", "Configuracion importada. Cierre y vuelva a abrir RosaCaster para aplicarla.");
        return;
    }
    juce::JUCEApplication::getInstance()->systemRequestedQuit();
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

    const auto logFile = Log::getLogFile();
    openFolderButton.onClick = [logFile]
    {
        if (logFile.existsAsFile()) logFile.revealToUser();
        else logFile.getParentDirectory().startAsProcess();
    };
    addAndMakeVisible (openFolderButton);
    pathLabel.setText ("Archivo: " + logFile.getFullPathName() + "   (cada 30 s se anota el estado del DSP y de cada plugin)",
                       juce::dontSendNotification);
    pathLabel.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (pathLabel);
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
    auto bottom = r.removeFromBottom (30);
    clearButton.setBounds (bottom.removeFromRight (110));
    bottom.removeFromRight (8);
    openFolderButton.setBounds (bottom.removeFromRight (230));
    pathLabel.setBounds (bottom);
    r.removeFromBottom (6);
    text.setBounds (r);
}
} // namespace rosa
