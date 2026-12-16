#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "RosaLookAndFeel.h"
#include "Core/Config.h"
#include "Core/Log.h"
#include "Audio/AudioEngine.h"
#include "Stream/Codecs.h"

namespace rosa
{
//==============================================================================
/** Estado global de la aplicacion compartido por los paneles. */
class AppController
{
public:
    explicit AppController (const juce::String& instance)
        : instanceName (instance),
          configFile (AppConfig::getInstanceDirectory (instance).getChildFile ("config.xml"))
    {
        Log::setLogFile (configFile.getParentDirectory().getChildFile ("rosacaster.log"));
        if (! config.load (configFile))
        {
            // Primera ejecucion: un encoder de ejemplo
            EncoderConfig e;
            e.id = makeUniqueId();
            e.name = "Principal MP3 128";
            e.enabled = true;
            e.password = "";
            config.encoders.push_back (e);
        }
        config.options.instanceName = instance;
    }

    AppConfig config;
    const juce::String instanceName;
    const juce::File configFile;
    AudioEngine engine;

    juce::String getFfmpeg() const { return Codecs::findFfmpeg (config.options.ffmpegPath); }

    /** Tras importar un respaldo se bloquea el guardado, para no pisar el archivo importado al cerrar. */
    bool saveBlocked = false;

    void save()
    {
        if (saveBlocked)
            return;
        config.dsp.plugins = engine.getDsp().capturePluginEntries();
        if (! config.save (configFile))
            Log::error ("Config", "No se pudo guardar " + configFile.getFullPathName());
    }

    bool applySource()
    {
        juce::String err;
        const bool ok = engine.startSource (config.source, getFfmpeg(), err);
        lastSourceError = ok ? juce::String() : err;
        return ok;
    }

    /** Abre (o apaga) el monitor de escucha segun la configuracion. */
    bool applyMonitor()
    {
        juce::String err;
        const bool ok = engine.getMonitor().open (config.source.monitorDeviceName, err);
        if (ok && config.source.monitorDeviceName.isNotEmpty())
            Log::info ("Monitor", "Escuchando la salida procesada en: " + config.source.monitorDeviceName);
        if (! ok)
            Log::error ("Monitor", err);
        lastMonitorError = ok ? juce::String() : err;
        return ok;
    }

    /** Llamar 1 vez por segundo desde el hilo de mensajes: mide cada plugin y cada 30 s lo anota en el registro. */
    void updateDiagnostics()
    {
        auto& dsp = engine.getDsp();
        const bool logNow = (++diagTicks % 30) == 0;

        if (logNow)
        {
            if (const int ov = engine.takeFifoOverflows(); ov > 0)
                Log::warn ("Diagnostico", "El procesado no dio abasto " + juce::String (ov)
                                          + " vez/veces en 30 s (se perdio audio). Un plugin usa demasiada CPU.");
            if (! engine.isDspActive())
                Log::warn ("Diagnostico", "DSP INACTIVO: la fuente va a " + juce::String (engine.getSampleRate(), 0)
                                           + " Hz y la cadena aun no esta preparada (el audio sale sin procesar)");
            else
                Log::info ("Diagnostico", "DSP activo a " + juce::String (engine.getSampleRate(), 0) + " Hz, "
                                           + juce::String (dsp.getNumPlugins()) + " plugin(s), "
                                           + "EQ " + (config.dsp.eqEnabled ? "si" : "no")
                                           + ", compresor " + (config.dsp.compEnabled ? "si" : "no")
                                           + ", limitador " + (config.dsp.limiterEnabled ? juce::String (config.dsp.limiterCeilingDb, 1) + " dB" : juce::String ("no"))
                                           + ", plugins " + (config.dsp.pluginsFirst ? "antes" : "despues") + " del EQ, "
                                           + juce::String (sizeof (void*) == 8 ? "64" : "32") + " bits, colchon "
                                           + juce::String (engine.getFifoMs(), 0) + " ms");
        }

        for (int i = 0; i < dsp.getNumPlugins(); ++i)
        {
            auto* p = dsp.getPlugin (i);
            if (p == nullptr) continue;
            p->lastSnapshot = p->takeSnapshot();
            if (! logNow) continue;

            const auto& sn = p->lastSnapshot;
            juce::String line;
            line << (i + 1) << ". " << p->getName() << " [" << p->getFormatName() << "] ";
            if (p->bypassed.load())
                line << "BYPASS (no se procesa)";
            else if (! sn.active)
                line << "NO RECIBE AUDIO (bloques totales: " << sn.blocks << ")";
            else
            {
                line << "bloques=" << sn.blocks
                     << " | entrada " << juce::String (sn.inDb, 1) << " dB -> salida " << juce::String (sn.outDb, 1) << " dB"
                     << " | diferencia " << juce::String (sn.diffDb, 1) << " dB";
                if (sn.inDb > -60.0f && sn.diffDb < sn.inDb - 60.0f)
                    line << "  << EL PLUGIN DEVUELVE EL AUDIO SIN CAMBIOS";
            }
            Log::info ("Diagnostico", line);
        }
    }
    int diagTicks = 0;

    void applyEncoders()  { engine.setEncoders (config.encoders, config.station, getFfmpeg()); }
    void applyMetadata()  { engine.setMetadataConfig (config.metadata); }
    void applyDspNative() { engine.getDsp().setNativeConfig (config.dsp); }

    void startAll() { engine.startStreaming(); Log::info ("RosaCaster", "Transmision iniciada"); }
    void stopAll()  { engine.stopStreaming();  Log::info ("RosaCaster", "Transmision detenida por el usuario"); }

    juce::String lastSourceError, lastMonitorError;
};

//==============================================================================
/** Panel semitransparente para que se vea el fondo de Rosa.FM. */
class GlassPanel : public juce::Component
{
public:
    void paint (juce::Graphics& g) override
    {
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 10.0f);
    }
};

//==============================================================================
/** Formulario simple: filas de etiqueta + control. */
class Form : public juce::Component
{
public:
    explicit Form (int labelWidth = 170) : labelW (labelWidth) {}

    void addRow (const juce::String& label, juce::Component& c, int height = 26)
    {
        auto* l = labels.add (new juce::Label ({}, label));
        l->setColour (juce::Label::textColourId, Colours::dimText);
        l->setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (l);
        addAndMakeVisible (c);
        rows.push_back ({ l, &c, height });
    }

    void addHeading (const juce::String& text)
    {
        auto* l = labels.add (new juce::Label ({}, text));
        l->setColour (juce::Label::textColourId, Colours::green);
        l->setFont (juce::FontOptions (16.0f, juce::Font::bold));
        addAndMakeVisible (l);
        rows.push_back ({ l, nullptr, 30 });
    }

    void setRowVisible (juce::Component& c, bool visible)
    {
        for (auto& r : rows)
            if (r.comp == &c)
            {
                r.visible = visible;
                r.label->setVisible (visible);
                c.setVisible (visible);
            }
        resized();
    }

    int getIdealHeight() const
    {
        int h = 8;
        for (auto& r : rows) if (r.visible) h += r.height + 6;
        return h;
    }

    void resized() override
    {
        int y = 4;
        for (auto& r : rows)
        {
            if (! r.visible) continue;
            if (r.comp == nullptr)
                r.label->setBounds (8, y, getWidth() - 16, r.height);
            else
            {
                r.label->setBounds (0, y, labelW, r.height);
                r.comp->setBounds (labelW + 8, y, getWidth() - labelW - 16, r.height);
            }
            y += r.height + 6;
        }
    }

private:
    struct Row { juce::Label* label; juce::Component* comp; int height; bool visible = true; };
    int labelW;
    juce::OwnedArray<juce::Label> labels;
    std::vector<Row> rows;
};

//==============================================================================
inline void styleHeading (juce::Label& l, float size = 18.0f)
{
    l.setColour (juce::Label::textColourId, Colours::green);
    l.setFont (juce::FontOptions (size, juce::Font::bold));
}

inline juce::String formatDuration (juce::RelativeTime t)
{
    auto s = (int) t.inSeconds();
    return juce::String::formatted ("%02d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
}

/** Muestra un mensaje sin bloquear. */
inline void showMessage (const juce::String& title, const juce::String& text, bool warning = false)
{
    juce::AlertWindow::showMessageBoxAsync (warning ? juce::MessageBoxIconType::WarningIcon
                                                    : juce::MessageBoxIconType::InfoIcon,
                                            title, text);
}
} // namespace rosa
