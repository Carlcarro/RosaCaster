#include "Panels.h"

namespace rosa
{
MetadataPanel::MetadataPanel (AppController& a) : app (a)
{
    const auto& m = app.config.metadata;

    modeBox.addItem ("Sin metadatos", 1);
    modeBox.addItem ("Texto manual", 2);
    modeBox.addItem ("Archivo de texto (ej. nowplaying.txt)", 3);
    modeBox.addItem ("Archivo XML (ej. exportado por RadioBOSS)", 4);
    modeBox.addItem ("URL (texto o XML)", 5);
    modeBox.setSelectedId ((int) m.mode + 1, juce::dontSendNotification);
    modeBox.onChange = [this] { updateVisibility(); };

    form.addHeading ("Fuente del titulo");
    form.addRow ("Leer desde", modeBox);
    form.addRow ("Texto", manualText);
    form.addRow ("", sendNowButton);
    form.addRow ("Archivo", filePath);
    form.addRow ("", browseButton);
    form.addRow ("", firstLine);
    form.addRow ("Elemento XML", xmlElement);
    form.addRow ("Plantilla", templateText);
    form.addRow ("URL", url);
    form.addRow ("Revisar cada (ms)", pollMs);
    form.addHeading ("Post-proceso");
    form.addRow ("Prefijo", prefix);
    form.addRow ("Sufijo", suffix);
    form.addRow ("Ignorar si contiene", ignore);
    form.addRow ("Si queda vacio, enviar", whenEmpty);
    addAndMakeVisible (form);

    manualText.setText (m.manualText);
    filePath.setText (m.filePath);
    firstLine.setToggleState (m.firstLineOnly, juce::dontSendNotification);
    xmlElement.setText (m.xmlElement);
    templateText.setText (m.templateText);
    url.setText (m.url);
    pollMs.setText (juce::String (m.pollMs));
    pollMs.setInputRestrictions (6, "0123456789");
    prefix.setText (m.prefix);
    suffix.setText (m.suffix);
    ignore.setText (m.ignoreIfContains);
    ignore.setTextToShowWhenEmpty ("separado por ;  ej: jingle;cortina;spot", juce::Colours::grey);
    whenEmpty.setText (m.textWhenEmpty);
    whenEmpty.setTextToShowWhenEmpty ("ej: Rosa.FM 107.5 - La de la musica bonita", juce::Colours::grey);

    browseButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Archivo de metadatos", juce::File (filePath.getText()), "*.txt;*.xml;*.*");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const juce::FileChooser& fc)
        {
            if (fc.getResult() != juce::File())
            {
                filePath.setText (fc.getResult().getFullPathName());
                if (fc.getResult().hasFileExtension (".xml"))
                    modeBox.setSelectedId (4);
            }
        });
    };
    sendNowButton.onClick = [this] { app.engine.pushTitleNow (manualText.getText().trim()); };
    applyButton.setColour (juce::TextButton::buttonColourId, Colours::darkGreen);
    applyButton.onClick = [this] { apply(); };
    addAndMakeVisible (applyButton);

    help.setText ("En la plantilla usa {ARTIST}, {TITLE}, {ALBUM}... o el nombre de cualquier atributo o "
                  "elemento del XML. Ejemplo RadioBOSS: elemento TRACK, plantilla {ARTIST} - {TITLE}. "
                  "En Ogg/Opus/FLAC el titulo no se puede actualizar en vivo por el servidor.",
                  juce::dontSendNotification);
    help.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (help);

    currentTitle.setFont (juce::FontOptions (17.0f, juce::Font::bold));
    currentTitle.setColour (juce::Label::textColourId, Colours::green);
    addAndMakeVisible (currentTitle);

    updateVisibility();
    startTimer (500);
}

void MetadataPanel::updateVisibility()
{
    const auto mode = (MetadataConfig::Mode) (modeBox.getSelectedId() - 1);
    using M = MetadataConfig::Mode;
    form.setRowVisible (manualText, mode == M::Manual);
    form.setRowVisible (sendNowButton, mode == M::Manual);
    form.setRowVisible (filePath, mode == M::TextFile || mode == M::XmlFile);
    form.setRowVisible (browseButton, mode == M::TextFile || mode == M::XmlFile);
    form.setRowVisible (firstLine, mode == M::TextFile || mode == M::Url);
    form.setRowVisible (xmlElement, mode == M::XmlFile || mode == M::Url);
    form.setRowVisible (templateText, mode == M::XmlFile || mode == M::Url);
    form.setRowVisible (url, mode == M::Url);
    form.setRowVisible (pollMs, mode == M::TextFile || mode == M::XmlFile || mode == M::Url);
    resized();
}

void MetadataPanel::apply()
{
    auto& m = app.config.metadata;
    m.mode = (MetadataConfig::Mode) (modeBox.getSelectedId() - 1);
    m.manualText = manualText.getText();
    m.filePath = filePath.getText().trim();
    m.firstLineOnly = firstLine.getToggleState();
    m.xmlElement = xmlElement.getText().trim();
    m.templateText = templateText.getText();
    m.url = url.getText().trim();
    m.pollMs = juce::jlimit (250, 60000, pollMs.getText().getIntValue());
    m.prefix = prefix.getText();
    m.suffix = suffix.getText();
    m.ignoreIfContains = ignore.getText();
    m.textWhenEmpty = whenEmpty.getText();
    app.applyMetadata();
    app.save();
}

void MetadataPanel::timerCallback()
{
    auto t = app.engine.getCurrentTitle();
    currentTitle.setText ("Ahora suena:  " + (t.isNotEmpty() ? t : juce::String ("(sin titulo)")), juce::dontSendNotification);
}

void MetadataPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    currentTitle.setBounds (r.removeFromTop (30));
    auto bottom = r.removeFromBottom (36);
    applyButton.setBounds (bottom.removeFromRight (160));
    help.setBounds (r.removeFromBottom (54));
    form.setBounds (r);
}
} // namespace rosa
