#include "Panels.h"
#include "Dsp/WinampDsp.h"

namespace rosa
{
namespace
{
    constexpr int knobW = 74, knobH = 84;
}

juce::Slider& DspPanel::makeKnob (const juce::String& name, double min, double max, double value, double skewMid,
                                  const juce::String& suffix, std::function<void (double)> onChange)
{
    auto* s = knobs.add (new juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow));
    s->setRange (min, max, (max - min) > 100 ? 1.0 : 0.1);
    if (skewMid > min && skewMid < max)
        s->setSkewFactorFromMidPoint (skewMid);
    s->setValue (value, juce::dontSendNotification);
    s->setTextValueSuffix (suffix);
    s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, knobW, 18);
    s->setDoubleClickReturnValue (true, value);
    s->onValueChange = [this, s, onChange] { onChange (s->getValue()); pushNative(); };
    addAndMakeVisible (s);

    auto* l = knobLabels.add (new juce::Label ({}, name));
    l->setJustificationType (juce::Justification::centred);
    l->setFont (juce::FontOptions (12.5f));
    l->setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (l);
    return *s;
}

DspPanel::DspPanel (AppController& a) : app (a)
{
    auto& d = app.config.dsp;

    nativeTitle.setText ("Procesamiento integrado", juce::dontSendNotification);
    pluginsTitle.setText ("Cadena de plugins (VST3 / VST2 / Winamp DSP)", juce::dontSendNotification);
    styleHeading (nativeTitle);
    styleHeading (pluginsTitle);
    addAndMakeVisible (nativeTitle);
    addAndMakeVisible (pluginsTitle);

    // 0-1: ganancias
    makeKnob ("Entrada", -24, 24, d.inputGainDb, 0, " dB", [this] (double v) { app.config.dsp.inputGainDb = (float) v; });
    makeKnob ("Salida", -24, 24, d.outputGainDb, 0, " dB", [this] (double v) { app.config.dsp.outputGainDb = (float) v; });

    // 2-16: EQ (ganancia, frecuencia, Q por banda)
    static const char* bandNames[] = { "Graves", "Medio-graves", "Medios", "Presencia", "Agudos" };
    for (size_t i = 0; i < 5; ++i)
    {
        auto& b = d.eqBands[i];
        makeKnob (juce::String (bandNames[i]) + " dB", -15, 15, b.gainDb, 0, " dB", [this, i] (double v) { app.config.dsp.eqBands[i].gainDb = (float) v; });
    }
    for (size_t i = 0; i < 5; ++i)
    {
        auto& b = d.eqBands[i];
        makeKnob ("Frecuencia", 20, 20000, b.frequency, 1000, " Hz", [this, i] (double v) { app.config.dsp.eqBands[i].frequency = (float) v; });
    }
    for (size_t i = 0; i < 5; ++i)
    {
        auto& b = d.eqBands[i];
        makeKnob ("Q", 0.2, 8, b.q, 1.0, "", [this, i] (double v) { app.config.dsp.eqBands[i].q = (float) v; });
    }

    // 17-21: compresor
    makeKnob ("Umbral", -48, 0, d.compThresholdDb, 0, " dB", [this] (double v) { app.config.dsp.compThresholdDb = (float) v; });
    makeKnob ("Relacion", 1, 20, d.compRatio, 4, ":1", [this] (double v) { app.config.dsp.compRatio = (float) v; });
    makeKnob ("Ataque", 0.1, 200, d.compAttackMs, 20, " ms", [this] (double v) { app.config.dsp.compAttackMs = (float) v; });
    makeKnob ("Liberacion", 5, 2000, d.compReleaseMs, 300, " ms", [this] (double v) { app.config.dsp.compReleaseMs = (float) v; });
    makeKnob ("Ganancia", 0, 24, d.compMakeupDb, 0, " dB", [this] (double v) { app.config.dsp.compMakeupDb = (float) v; });

    // 22-23: limitador
    makeKnob ("Techo", -12, 0, d.limiterCeilingDb, 0, " dB", [this] (double v) { app.config.dsp.limiterCeilingDb = (float) v; });
    makeKnob ("Liberacion", 5, 1000, d.limiterReleaseMs, 150, " ms", [this] (double v) { app.config.dsp.limiterReleaseMs = (float) v; });

    eqToggle.setToggleState (d.eqEnabled, juce::dontSendNotification);
    compToggle.setToggleState (d.compEnabled, juce::dontSendNotification);
    limToggle.setToggleState (d.limiterEnabled, juce::dontSendNotification);
    pluginsFirstToggle.setToggleState (d.pluginsFirst, juce::dontSendNotification);
    eqToggle.onClick = [this] { app.config.dsp.eqEnabled = eqToggle.getToggleState(); pushNative(); };
    compToggle.onClick = [this] { app.config.dsp.compEnabled = compToggle.getToggleState(); pushNative(); };
    limToggle.onClick = [this] { app.config.dsp.limiterEnabled = limToggle.getToggleState(); pushNative(); };
    pluginsFirstToggle.onClick = [this] { app.config.dsp.pluginsFirst = pluginsFirstToggle.getToggleState(); pushNative(); };
    for (auto* t : { &eqToggle, &compToggle, &limToggle, &pluginsFirstToggle })
        addAndMakeVisible (t);

    // Plugins
    pluginList.setRowHeight (46);
    pluginList.setColour (juce::ListBox::backgroundColourId, juce::Colour (0x99101010));
    addAndMakeVisible (pluginList);
    for (auto* b : { &addButton, &removeButton, &upButton, &downButton, &editorButton })
        addAndMakeVisible (b);
    addAndMakeVisible (bypassToggle);
    latencyLabel.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (latencyLabel);

    addButton.onClick = [this] { addPlugin(); };
    removeButton.onClick = [this]
    {
        auto r = pluginList.getSelectedRow();
        if (r >= 0) { app.engine.getDsp().removePlugin (r); pluginsChanged(); }
    };
    upButton.onClick = [this]
    {
        auto r = pluginList.getSelectedRow();
        if (r > 0) { app.engine.getDsp().movePlugin (r, r - 1); pluginList.selectRow (r - 1); pluginsChanged(); }
    };
    downButton.onClick = [this]
    {
        auto r = pluginList.getSelectedRow();
        if (r >= 0 && r < app.engine.getDsp().getNumPlugins() - 1)
        { app.engine.getDsp().movePlugin (r, r + 1); pluginList.selectRow (r + 1); pluginsChanged(); }
    };
    editorButton.onClick = [this]
    {
        if (auto* p = app.engine.getDsp().getPlugin (pluginList.getSelectedRow()))
            p->showEditor();
    };
    bypassToggle.onClick = [this]
    {
        if (auto* p = app.engine.getDsp().getPlugin (pluginList.getSelectedRow()))
        {
            p->bypassed = bypassToggle.getToggleState();
            Log::info ("DSP", p->getName() + (p->bypassed.load() ? ": BYPASS activado (no procesa)" : ": procesando"));
            pluginsChanged();
        }
    };

    startTimer (1000);
}

DspPanel::~DspPanel()
{
    if (dirty) app.save();
}

void DspPanel::pushNative()
{
    app.applyDspNative();
    dirty = true;
}

void DspPanel::timerCallback()
{
    // Guardado diferido para no escribir el disco en cada movimiento de perilla
    if (dirty)
    {
        dirty = false;
        app.save();
    }
    const int lat = app.engine.getDsp().getTotalLatencySamples();
    const double sr = juce::jmax (1.0, app.engine.getSampleRate());
    latencyLabel.setText ("Latencia de plugins: " + juce::String (lat) + " muestras (" + juce::String (lat * 1000.0 / sr, 1) + " ms)",
                          juce::dontSendNotification);
    pluginList.repaint();   // medicion en vivo de cada plugin
}

void DspPanel::pluginsChanged()
{
    pluginList.updateContent();
    pluginList.repaint();
    selectedRowsChanged (pluginList.getSelectedRow());
    app.save();
}

void DspPanel::addPlugin()
{
    juce::PopupMenu m;
    m.addItem (1, "Archivo de plugin (.dll VST2 / Winamp DSP, o .vst3 de un solo archivo)");
    m.addItem (2, "Carpeta de plugin VST3 (paquete .vst3)");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addButton), [this] (int choice)
    {
        if (choice == 0) return;
        const bool folder = choice == 2;
        auto start = juce::File ("C:\\Program Files\\Common Files\\VST3");
        if (! start.isDirectory())
            start = juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory);
        chooser = std::make_unique<juce::FileChooser> (folder ? "Elegir la carpeta .vst3 del plugin"
                                                              : "Elegir plugin (.dll de VST2, dsp_*.dll de Winamp o .vst3)",
                                                       start, folder ? juce::String() : juce::String ("*.dll;*.vst3"));
        const int flags = juce::FileBrowserComponent::openMode
                        | (folder ? juce::FileBrowserComponent::canSelectDirectories : juce::FileBrowserComponent::canSelectFiles);
        chooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f == juce::File()) return;
            // Si se eligio el binario dentro de un paquete VST3, subir hasta la carpeta .vst3
            for (auto p = f.getParentDirectory(); p.getFullPathName().length() > 3; p = p.getParentDirectory())
                if (p.hasFileExtension (".vst3") && p.isDirectory()) { f = p; break; }
            addPluginFile (f);
        });
    });
}

void DspPanel::addPluginFile (const juce::File& f)
{
    int module = 0;
    if (! f.hasFileExtension (".vst3") && WinampDspPlugin::looksLikeWinampDsp (f))
    {
        juce::String err;
        auto modules = WinampDspPlugin::listModules (f, err);
        if (modules.size() > 1)
        {
            juce::PopupMenu m;
            for (int i = 0; i < modules.size(); ++i)
                m.addItem (i + 1, modules[i]);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addButton), [this, f] (int chosen)
            {
                if (chosen <= 0) return;
                juce::String e;
                if (auto p = app.engine.getDsp().loadPluginFile (f, chosen - 1, e))
                {
                    app.engine.getDsp().addPlugin (std::move (p));
                    pluginsChanged();
                }
                else showMessage ("No se pudo cargar el plugin", e, true);
            });
            return;
        }
    }

    juce::String err;
    auto p = app.engine.getDsp().loadPluginFile (f, module, err);
    if (p == nullptr)
    {
        showMessage ("No se pudo cargar el plugin", err, true);
        return;
    }
    Log::info ("DSP", "Plugin agregado: " + p->getName() + " (" + p->getFormatName() + ")");
    auto* raw = p.get();
    app.engine.getDsp().addPlugin (std::move (p));
    pluginsChanged();
    pluginList.selectRow (app.engine.getDsp().getNumPlugins() - 1);
    raw->showEditor();
}

int DspPanel::getNumRows() { return app.engine.getDsp().getNumPlugins(); }

void DspPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    auto* p = app.engine.getDsp().getPlugin (row);
    if (p == nullptr) return;
    if (selected) g.fillAll (Colours::green.withAlpha (0.25f));
    g.setColour (p->bypassed ? Colours::dimText : Colours::text);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    const int h1 = h / 2 + 2;
    g.drawText (juce::String (row + 1) + ".  " + p->getName(), 8, 0, w - 130, h1, juce::Justification::centredLeft, true);
    g.setFont (juce::FontOptions (12.0f));
    g.setColour (p->bypassed ? Colours::orange : Colours::green);
    g.drawText (p->bypassed ? "BYPASS" : p->getFormatName(), w - 120, 0, 112, h1, juce::Justification::centredRight);

    // Medicion en vivo: cuanto cambia el audio este plugin
    const auto& sn = p->lastSnapshot;
    juce::String info;
    auto colour = Colours::dimText;
    if (p->bypassed.load())
        info = "sin procesar (bypass)";
    else if (! sn.active)
    {
        info = "NO RECIBE AUDIO";
        colour = Colours::red;
    }
    else
    {
        info << "entra " << juce::String (sn.inDb, 1) << " dB  ->  sale " << juce::String (sn.outDb, 1) << " dB";
        if (sn.inDb > -60.0f && sn.diffDb < sn.inDb - 60.0f)
        {
            info << "   (SIN CAMBIOS)";
            colour = Colours::orange;
        }
        else
        {
            info << "   (procesando)";
            colour = Colours::green;
        }
    }
    g.setColour (colour);
    g.drawText (info, 26, h1 - 4, w - 34, h - h1, juce::Justification::centredLeft, true);
}

void DspPanel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    if (auto* p = app.engine.getDsp().getPlugin (row))
        p->showEditor();
}

void DspPanel::selectedRowsChanged (int row)
{
    auto* p = app.engine.getDsp().getPlugin (row);
    bypassToggle.setEnabled (p != nullptr);
    bypassToggle.setToggleState (p != nullptr && p->bypassed.load(), juce::dontSendNotification);
}

void DspPanel::paint (juce::Graphics& g)
{
    GlassPanel::paint (g);
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    for (auto& r : groupAreas)
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
}

void DspPanel::resized()
{
    groupAreas.clear();
    auto r = getLocalBounds().reduced (12);
    auto left = r.removeFromLeft (juce::jmax (560, r.getWidth() * 58 / 100));
    r.removeFromLeft (12);

    nativeTitle.setBounds (left.removeFromTop (28));

    auto placeKnob = [this] (int index, int x, int y)
    {
        knobLabels[index]->setBounds (x, y, knobW, 16);
        knobs[index]->setBounds (x, y + 16, knobW, knobH - 16);
    };

    // Fila 1: ganancias + opciones
    auto row = left.removeFromTop (knobH + 8);
    groupAreas.push_back (row);
    placeKnob (0, row.getX() + 6, row.getY() + 4);
    placeKnob (1, row.getX() + 6 + knobW, row.getY() + 4);
    pluginsFirstToggle.setBounds (row.getX() + 2 * knobW + 30, row.getY() + 30, 300, 24);
    left.removeFromTop (6);

    // EQ: 3 filas x 5 bandas
    auto eqArea = left.removeFromTop (24 + 3 * knobH + 8);
    groupAreas.push_back (eqArea);
    eqToggle.setBounds (eqArea.getX() + 6, eqArea.getY() + 2, 160, 22);
    for (int rowIdx = 0; rowIdx < 3; ++rowIdx)
        for (int band = 0; band < 5; ++band)
            placeKnob (2 + rowIdx * 5 + band, eqArea.getX() + 6 + band * (knobW + 8), eqArea.getY() + 24 + rowIdx * knobH);
    left.removeFromTop (6);

    // Compresor + limitador
    auto dyn = left.removeFromTop (24 + knobH + 6);
    groupAreas.push_back (dyn);
    compToggle.setBounds (dyn.getX() + 6, dyn.getY() + 2, 160, 22);
    for (int i = 0; i < 5; ++i)
        placeKnob (17 + i, dyn.getX() + 6 + i * knobW, dyn.getY() + 24);
    const int limX = dyn.getX() + 6 + 5 * knobW + 16;
    limToggle.setBounds (limX, dyn.getY() + 2, 160, 22);
    placeKnob (22, limX, dyn.getY() + 24);
    placeKnob (23, limX + knobW, dyn.getY() + 24);

    // Plugins
    pluginsTitle.setBounds (r.removeFromTop (28));
    latencyLabel.setBounds (r.removeFromBottom (22));
    auto buttons = r.removeFromBottom (32);
    r.removeFromBottom (6);
    auto buttons2 = r.removeFromBottom (32);
    r.removeFromBottom (6);
    pluginList.setBounds (r);
    addButton.setBounds (buttons2.removeFromLeft (150));
    buttons2.removeFromLeft (6);
    editorButton.setBounds (buttons2.removeFromLeft (130));
    buttons2.removeFromLeft (6);
    bypassToggle.setBounds (buttons2);
    for (auto* b : { &upButton, &downButton, &removeButton })
    {
        b->setBounds (buttons.removeFromLeft (90));
        buttons.removeFromLeft (6);
    }
}
} // namespace rosa
