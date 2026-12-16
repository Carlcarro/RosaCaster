#include "MainComponent.h"
#include "RosaAssets.h"

namespace rosa
{
//==============================================================================
void LevelMeter::setLevels (const AudioEngine::Levels& lv)
{
    const float p[2] = { lv.peakL, lv.peakR };
    const float r[2] = { lv.rmsL, lv.rmsR };
    for (int c = 0; c < 2; ++c)
    {
        peak[c] = juce::jmax (p[c], peak[c] * 0.80f);
        rms[c] = juce::jmax (r[c], rms[c] * 0.85f);
        if (p[c] >= hold[c]) { hold[c] = p[c]; holdCount[c] = 30; }
        else if (--holdCount[c] <= 0) hold[c] *= 0.92f;
    }
    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xcc0a0a0a));
    g.fillRoundedRectangle (area, 8.0f);

    auto inner = area.reduced (8.0f, 26.0f);
    auto toY = [&] (float gain)
    {
        const float db = juce::jlimit (-60.0f, 0.0f, juce::Decibels::gainToDecibels (gain, -60.0f));
        return inner.getBottom() - inner.getHeight() * (db + 60.0f) / 60.0f;
    };

    const float barW = (inner.getWidth() - 22.0f) / 2.0f;
    for (int c = 0; c < 2; ++c)
    {
        auto bar = juce::Rectangle<float> (inner.getX() + c * (barW + 4.0f), inner.getY(), barW, inner.getHeight());
        g.setColour (juce::Colour (0xff1a1a1a));
        g.fillRect (bar);

        juce::ColourGradient grad (Colours::red, bar.getX(), bar.getY(), Colours::green, bar.getX(), bar.getBottom(), false);
        grad.addColour (0.12, Colours::orange);
        grad.addColour (0.3, Colours::green);
        g.setGradientFill (grad);
        g.fillRect (bar.withTop (toY (peak[c])));

        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillRect (bar.withTop (toY (rms[c])).withWidth (barW * 0.35f));

        g.setColour (hold[c] > 0.97f ? Colours::red : Colours::text);
        g.fillRect (bar.getX(), toY (hold[c]) - 1.0f, barW, 2.0f);

        g.setColour (Colours::dimText);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (c == 0 ? "L" : "R", bar.withY (area.getBottom() - 22.0f).withHeight (18.0f), juce::Justification::centred);
    }

    // Escala
    g.setFont (juce::FontOptions (10.0f));
    for (int db : { 0, -6, -12, -18, -24, -36, -48 })
    {
        const float y = toY (juce::Decibels::decibelsToGain ((float) db));
        g.setColour (Colours::dimText);
        g.drawText (juce::String (db), (int) (inner.getRight() - 20.0f), (int) y - 6, 22, 12, juce::Justification::centredRight);
    }

    const float top = juce::jmax (hold[0], hold[1]);
    g.setColour (top > 0.97f ? Colours::red : Colours::green);
    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.drawText (juce::String (juce::Decibels::gainToDecibels (top, -60.0f), 1) + " dB",
                area.withHeight (22.0f).withY (area.getY() + 2.0f), juce::Justification::centred);
}

//==============================================================================
MainComponent::MainComponent (AppController& a) : app (a)
{
    setLookAndFeel (&lnf);
    juce::LookAndFeel::setDefaultLookAndFeel (&lnf);

    background = juce::ImageCache::getFromMemory (RosaAssets::background_jpg, RosaAssets::background_jpgSize);
    logo = juce::ImageCache::getFromMemory (RosaAssets::logo_png, RosaAssets::logo_pngSize);

    statusLabel.setFont (juce::FontOptions (30.0f, juce::Font::bold));
    statusLabel.setJustificationType (juce::Justification::centredLeft);
    titleLabel.setFont (juce::FontOptions (17.0f));
    titleLabel.setColour (juce::Label::textColourId, Colours::text);
    listenersLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    listenersLabel.setJustificationType (juce::Justification::centredRight);
    clockLabel.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    clockLabel.setJustificationType (juce::Justification::centredRight);
    clockLabel.setColour (juce::Label::textColourId, Colours::text);
    footer.setFont (juce::FontOptions (13.0f));
    footer.setColour (juce::Label::textColourId, Colours::dimText);

    for (auto* l : { &statusLabel, &titleLabel, &listenersLabel, &clockLabel, &footer })
        addAndMakeVisible (l);

    streamButton.onClick = [this] { toggleStreaming(); };
    addAndMakeVisible (streamButton);
    addAndMakeVisible (meter);

    tabs.setTabBarDepth (38);
    tabs.setOutline (0);
    const auto tabBg = juce::Colours::transparentBlack;
    tabs.addTab ("Encoders", tabBg, new EncodersPanel (app), true);
    tabs.addTab ("Fuente", tabBg, new SourcePanel (app), true);
    tabs.addTab ("DSP / VST", tabBg, new DspPanel (app), true);
    tabs.addTab ("Metadatos", tabBg, new MetadataPanel (app), true);
    tabs.addTab ("Programador", tabBg, new SchedulerPanel (app), true);
    tabs.addTab ("Opciones", tabBg, new OptionsPanel (app, [this] { if (onOptionsChanged) onOptionsChanged(); }), true);
    tabs.addTab ("Registro", tabBg, new LogPanel(), true);
    addAndMakeVisible (tabs);

    setSize (1180, 780);
    startTimerHz (20);
}

MainComponent::~MainComponent()
{
    stopTimer();
    tabs.clearTabs();
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void MainComponent::toggleStreaming()
{
    if (app.engine.isAnyStreaming())
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Detener transmision",
                                            "Seguro que quieres sacar la radio del aire?", "Detener", "Cancelar", this,
                                            juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) app.stopAll(); }));
    }
    else
    {
        bool anyEnabled = false;
        for (auto& e : app.config.encoders) anyEnabled = anyEnabled || e.enabled;
        if (! anyEnabled)
        {
            showMessage ("Sin encoders", "Agrega o habilita al menos un encoder en la pestana Encoders.", true);
            return;
        }
        app.startAll();
    }
}

void MainComponent::timerCallback()
{
    meter.setLevels (app.engine.getAndResetLevels());

    if (tickCount % 20 == 19)
        app.updateDiagnostics();

    if (++tickCount % 5 != 0)
        return;

    // Estado general
    auto views = app.engine.getEncoderViews();
    int onAir = 0, connecting = 0, waiting = 0, listeners = 0, peak = 0;
    bool anyStats = false;
    for (auto& v : views)
    {
        switch (v.status.state)
        {
            case EncoderInstance::State::OnAir:      ++onAir; break;
            case EncoderInstance::State::Connecting: ++connecting; break;
            case EncoderInstance::State::Waiting:    ++waiting; break;
            default: break;
        }
        if (v.status.listeners >= 0)
        {
            anyStats = true;
            listeners += v.status.listeners;
            peak += juce::jmax (0, v.status.peakListeners);
        }
    }

    const bool streaming = app.engine.isAnyStreaming();
    if (onAir > 0)
    {
        statusLabel.setText ("AL AIRE  " + juce::String (onAir) + "/" + juce::String (views.size())
                             + (waiting > 0 ? "  (" + juce::String (waiting) + " con error)" : juce::String()),
                             juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, waiting > 0 ? Colours::orange : Colours::green);
    }
    else if (streaming)
    {
        statusLabel.setText (connecting > 0 ? "CONECTANDO..." : "SIN CONEXION - REINTENTANDO", juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, connecting > 0 ? Colours::orange : Colours::red);
    }
    else
    {
        statusLabel.setText ("FUERA DEL AIRE", juce::dontSendNotification);
        statusLabel.setColour (juce::Label::textColourId, Colours::dimText);
    }

    streamButton.setButtonText (streaming ? "DETENER TRANSMISION" : "INICIAR TRANSMISION");
    streamButton.setColour (juce::TextButton::buttonColourId, streaming ? Colours::red : Colours::darkGreen);

    auto title = app.engine.getCurrentTitle();
    titleLabel.setText (juce::String (juce::CharPointer_UTF8 ("\xe2\x99\xaa  ")) + (title.isNotEmpty() ? title : juce::String ("(sin titulo)")),
                        juce::dontSendNotification);

    listenersLabel.setText (anyStats ? "Oyentes: " + juce::String (listeners) + "   Pico: " + juce::String (peak) : juce::String(),
                            juce::dontSendNotification);
    listenersLabel.setColour (juce::Label::textColourId, Colours::green);
    clockLabel.setText (juce::Time::getCurrentTime().formatted ("%H:%M:%S"), juce::dontSendNotification);

    auto silentMs = app.engine.getSilentMs();
    juce::String foot = app.engine.getSourceDescription() + "   |   " + juce::String (app.engine.getSampleRate(), 0) + " Hz";
    if (silentMs > 10000)
        foot << "   |   SILENCIO DETECTADO (" << (int) (silentMs / 1000) << " s)";
    footer.setText (foot, juce::dontSendNotification);
    footer.setColour (juce::Label::textColourId, silentMs > 10000 ? Colours::orange : Colours::dimText);

    if (silentMs > 30000 && streaming && ! silenceWarned)
    {
        Log::warn ("Fuente", "Mas de 30 segundos de silencio en la entrada");
        silenceWarned = true;
    }
    if (silentMs < 1000) silenceWarned = false;

    // Programador horario (cada ~5 s)
    if (tickCount % 100 == 0)
        SchedulerPanel::tick (app);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0b0b0b));
    if (background.isValid())
        g.drawImage (background, getLocalBounds().toFloat(), juce::RectanglePlacement::fillDestination);
    // Velo oscuro para legibilidad
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xb0000000), 0, 0, juce::Colour (0x80000000), 0, (float) getHeight(), false));
    g.fillAll();

    // Cabecera
    auto header = getLocalBounds().removeFromTop (112).reduced (10, 8).toFloat();
    g.setColour (juce::Colour (0xaa000000));
    g.fillRoundedRectangle (header, 12.0f);
    if (logo.isValid())
    {
        auto logoArea = header.reduced (12.0f, 6.0f).removeFromLeft (270.0f);
        g.drawImage (logo, logoArea, juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid);
    }
}

void MainComponent::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (112).reduced (10, 8);
    header.removeFromLeft (300);
    auto right = header.removeFromRight (420).reduced (10, 12);
    auto rightTop = right.removeFromTop (40);
    clockLabel.setBounds (rightTop.removeFromLeft (150));
    streamButton.setBounds (rightTop.withTrimmedLeft (10));
    listenersLabel.setBounds (right.withTrimmedTop (8));
    auto mid = header.reduced (10, 10);
    statusLabel.setBounds (mid.removeFromTop (44));
    titleLabel.setBounds (mid);

    footer.setBounds (r.removeFromBottom (26).reduced (14, 2));
    r.reduce (10, 4);
    meter.setBounds (r.removeFromLeft (84).withTrimmedTop (42));
    r.removeFromLeft (8);
    tabs.setBounds (r);
}
} // namespace rosa
