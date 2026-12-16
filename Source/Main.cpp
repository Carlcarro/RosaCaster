#include <juce_gui_extra/juce_gui_extra.h>
#include "UI/MainComponent.h"
#include "RosaAssets.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace rosa
{
//==============================================================================
/** Ajustes del sistema que dependen de las opciones (autoarranque, reinicio, suspension). */
static void applySystemOptions (const AppConfig& cfg, const juce::String& instance)
{
   #if JUCE_WINDOWS
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName();
    const auto runKey = juce::String ("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\RosaCaster - ") + instance;
    if (cfg.options.startWithWindows)
        juce::WindowsRegistry::setValue (runKey, "\"" + exe + "\" --instance=\"" + instance + "\" --autostart");
    else if (juce::WindowsRegistry::valueExists (runKey))
        juce::WindowsRegistry::deleteValue (runKey);

    if (cfg.options.restartOnCrash)
    {
        // Windows reinicia el programa si se cae o se cuelga (tras al menos 60 s de ejecucion)
        const auto args = "--instance=\"" + instance + "\" --autostart";
        RegisterApplicationRestart (args.toWideCharPointer(), 0);
    }
    else
        UnregisterApplicationRestart();

    SetThreadExecutionState (cfg.options.preventSleep ? (ES_CONTINUOUS | ES_SYSTEM_REQUIRED) : ES_CONTINUOUS);
   #else
    juce::ignoreUnused (cfg, instance);
   #endif
}

//==============================================================================
class TrayIcon : public juce::SystemTrayIconComponent
{
public:
    TrayIcon (std::function<void()> show, std::function<void()> quit) : onShow (std::move (show)), onQuit (std::move (quit))
    {
        auto img = juce::ImageCache::getFromMemory (RosaAssets::logo_png, RosaAssets::logo_pngSize);
        auto icon = juce::Image (juce::Image::ARGB, 64, 64, true);
        {
            juce::Graphics g (icon);
            g.drawImage (img, juce::Rectangle<float> (0, 0, 64, 64), juce::RectanglePlacement::centred);
        }
        setIconImage (icon, icon);
        setIconTooltip ("RosaCaster");
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            juce::PopupMenu m;
            m.addItem (1, "Mostrar RosaCaster");
            m.addSeparator();
            m.addItem (2, "Salir");
            m.showMenuAsync ({}, [this] (int r)
            {
                if (r == 1) onShow();
                if (r == 2) onQuit();
            });
        }
        else
            onShow();
    }

private:
    std::function<void()> onShow, onQuit;
};

//==============================================================================
class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow (const juce::String& name, AppController& a)
        : juce::DocumentWindow (name, juce::Colour (0xff101010), juce::DocumentWindow::allButtons), app (a)
    {
        setUsingNativeTitleBar (true);
        auto* mc = new MainComponent (app);
        mc->onOptionsChanged = [this] { applySystemOptions (app.config, app.instanceName); };
        setContentOwned (mc, true);
        setResizable (true, true);
        setResizeLimits (1000, 700, 4000, 3000);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        if (app.config.options.minimizeToTray)
        {
            showTray();
            setVisible (false);
            return;
        }
        requestQuit();
    }

    void requestQuit()
    {
        if (app.config.options.askOnClose && app.engine.isAnyStreaming())
        {
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Cerrar RosaCaster",
                                                "La radio esta al aire. Si cierras, la transmision se detiene.\nCerrar de todas formas?",
                                                "Cerrar", "Cancelar", this,
                                                juce::ModalCallbackFunction::create ([] (int r)
            {
                if (r == 1) juce::JUCEApplication::getInstance()->systemRequestedQuit();
            }));
            return;
        }
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }

    void showTray()
    {
        if (tray == nullptr)
            tray = std::make_unique<TrayIcon> ([this] { setVisible (true); toFront (true); },
                                               [this] { setVisible (true); requestQuit(); });
    }

private:
    AppController& app;
    std::unique_ptr<TrayIcon> tray;
};

//==============================================================================
class RosaCasterApplication : public juce::JUCEApplication, private juce::Timer
{
public:
    const juce::String getApplicationName() override    { return "RosaCaster"; }
    const juce::String getApplicationVersion() override { return ROSACASTER_VERSION; }
    bool moreThanOneInstanceAllowed() override          { return true; }   // una por perfil (--instance)

    void initialise (const juce::String& commandLine) override
    {
        juce::String instance = "Principal";
        bool autostart = false, restarted = false;
        for (auto& a : juce::StringArray::fromTokens (commandLine, true))
        {
            auto arg = a.unquoted();
            if (arg.startsWith ("--instance="))
                instance = arg.fromFirstOccurrenceOf ("=", false, false).unquoted().trim();
            if (arg == "--autostart")
                autostart = true;
            if (arg == "--restarted")
                restarted = true;
        }
        if (instance.isEmpty()) instance = "Principal";

        lock = std::make_unique<juce::InterProcessLock> ("RosaCaster_" + juce::File::createLegalFileName (instance));
        if (! lock->enter (restarted ? 20000 : 0))   // al reiniciar, esperar a que cierre la anterior
        {
            juce::AlertWindow::showMessageBox (juce::MessageBoxIconType::WarningIcon, "RosaCaster",
                                               "La instancia \"" + instance + "\" ya esta abierta.\n"
                                               "Para otra emisora usa: RosaCaster.exe --instance=OtroNombre");
            quit();
            return;
        }

        app = std::make_unique<AppController> (instance);
        Log::info ("RosaCaster", "Iniciando RosaCaster " ROSACASTER_VERSION " (" +
                   juce::String (sizeof (void*) == 8 ? "64" : "32") + " bits), instancia \"" + instance + "\"");

        // Restaurar motor
        // Primero la fuente, para que los plugins se preparen a la frecuencia real
        app->applyDspNative();
        app->applyMetadata();
        app->applyEncoders();
        if (! app->applySource())
            Log::error ("Fuente", app->lastSourceError);
        auto pluginErrors = app->engine.getDsp().restorePlugins (app->config.dsp.plugins);
        app->applyMonitor();

        applySystemOptions (app->config, instance);

        auto title = "RosaCaster - " + app->config.station.name;
        if (instance != "Principal") title << "  [" << instance << "]";
        window = std::make_unique<MainWindow> (title, *app);

        if (! pluginErrors.isEmpty())
            showMessage ("Plugins", "Algunos plugins no se pudieron cargar:\n\n" + pluginErrors.joinIntoString ("\n"), true);

        if (autostart || app->config.options.startStreamingOnLaunch)
            app->startAll();

        startTimer (120000);   // guardar estado de plugins cada 2 minutos
    }

    void shutdown() override
    {
        stopTimer();
        if (app != nullptr)
        {
            app->save();
            app->engine.stopStreaming();
        }
        window.reset();
        app.reset();
        lock.reset();
    }

    void systemRequestedQuit() override { quit(); }

    void anotherInstanceStarted (const juce::String&) override
    {
        if (window != nullptr) { window->setVisible (true); window->toFront (true); }
    }

private:
    void timerCallback() override { if (app != nullptr) app->save(); }

    std::unique_ptr<juce::InterProcessLock> lock;
    std::unique_ptr<AppController> app;
    std::unique_ptr<MainWindow> window;
};
} // namespace rosa

START_JUCE_APPLICATION (rosa::RosaCasterApplication)
