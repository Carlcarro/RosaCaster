#pragma once
#include "Common.h"

namespace rosa
{
//==============================================================================
class EncodersPanel : public GlassPanel, private juce::TableListBoxModel, private juce::Timer
{
public:
    explicit EncodersPanel (AppController&);
    void resized() override;

private:
    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell (juce::Graphics&, int row, int col, int w, int h, bool selected) override;
    void cellClicked (int row, int col, const juce::MouseEvent&) override;
    void cellDoubleClicked (int row, int col, const juce::MouseEvent&) override;
    void timerCallback() override;

    void editEncoder (int index);  // -1 = nuevo
    void removeSelected();
    void duplicateSelected();
    void commit();

    AppController& app;
    juce::TableListBox table;
    juce::TextButton addButton { "Agregar" }, editButton { "Editar" }, dupButton { "Duplicar" },
                     removeButton { "Eliminar" }, startButton { "Iniciar seleccionado" }, stopButton { "Detener seleccionado" };
    juce::Label hint;
    std::vector<AudioEngine::EncoderView> views;
};

//==============================================================================
class SourcePanel : public GlassPanel, private juce::Timer
{
public:
    explicit SourcePanel (AppController&);
    ~SourcePanel() override;
    void resized() override;

private:
    void timerCallback() override;
    void refreshLoopbackDevices();
    void updateVisibility();
    void apply();
    void refreshMonitorDevices();
    void applyMonitorChoice();
    bool monitorWouldFeedBack (const juce::String& monitorName) const;

    AppController& app;
    juce::Label title;
    juce::ComboBox typeBox, loopbackBox, rateBox, monitorBox;
    juce::StringArray monitorDevices;
    juce::Label monitorHint;
    juce::TextButton refreshButton { "Actualizar lista" }, applyButton { "Aplicar fuente" };
    juce::TextEditor urlEditor;
    juce::Label status, loopbackHint;
    std::unique_ptr<juce::AudioDeviceSelectorComponent> deviceSelector;
    std::vector<LoopbackInput::DeviceInfo> loopbackDevices;
    Form form;
};

//==============================================================================
class DspPanel : public GlassPanel, private juce::ListBoxModel, private juce::Timer
{
public:
    explicit DspPanel (AppController&);
    ~DspPanel() override;
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int) override;
    void timerCallback() override;

    void pushNative();
    void addPlugin();
    void addPluginFile (const juce::File&);
    void pluginsChanged();
    juce::Slider& makeKnob (const juce::String& name, double min, double max, double value, double skewMid,
                            const juce::String& suffix, std::function<void (double)> onChange);

    AppController& app;
    juce::Label nativeTitle, pluginsTitle, latencyLabel;
    juce::ToggleButton eqToggle { "Ecualizador" }, compToggle { "Compresor" }, limToggle { "Limitador final" },
                       pluginsFirstToggle { "Plugins antes del EQ/compresor" }, bypassToggle { "Bypass" };
    juce::OwnedArray<juce::Slider> knobs;
    juce::OwnedArray<juce::Label> knobLabels;
    std::vector<juce::Rectangle<int>> groupAreas;
    juce::ListBox pluginList { "plugins", this };
    juce::TextButton addButton { "Agregar plugin..." }, removeButton { "Quitar" }, upButton { "Subir" },
                     downButton { "Bajar" }, editorButton { "Abrir interfaz" };
    std::unique_ptr<juce::FileChooser> chooser;
    bool dirty = false;
};

//==============================================================================
class MetadataPanel : public GlassPanel, private juce::Timer
{
public:
    explicit MetadataPanel (AppController&);
    void resized() override;

private:
    void timerCallback() override;
    void updateVisibility();
    void apply();

    AppController& app;
    Form form;
    juce::ComboBox modeBox;
    juce::TextEditor manualText, filePath, xmlElement, templateText, url, pollMs, prefix, suffix, ignore, whenEmpty;
    juce::ToggleButton firstLine { "Usar solo la primera linea" };
    juce::TextButton browseButton { "Buscar..." }, applyButton { "Aplicar" }, sendNowButton { "Enviar este texto ahora" };
    juce::Label currentTitle, help;
    std::unique_ptr<juce::FileChooser> chooser;
};

//==============================================================================
class SchedulerPanel : public GlassPanel, private juce::ListBoxModel
{
public:
    explicit SchedulerPanel (AppController&);
    void resized() override;

    /** Llamado cada pocos segundos por la ventana principal. */
    static void tick (AppController&);

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged (int) override;
    void loadSelected();
    void storeSelected();
    void commit();

    AppController& app;
    juce::ToggleButton enableToggle { "Activar programador horario" };
    juce::ListBox list { "schedule", this };
    juce::TextButton addButton { "Agregar" }, removeButton { "Eliminar" }, saveButton { "Guardar cambios" };
    juce::OwnedArray<juce::ToggleButton> dayToggles;
    juce::TextEditor startTime, stopTime;
    juce::ComboBox encoderBox;
    juce::ToggleButton itemEnabled { "Activa" };
    juce::Label info;
    Form form;
    juce::Component daysRow;
};

//==============================================================================
class OptionsPanel : public GlassPanel
{
public:
    OptionsPanel (AppController&, std::function<void()> onApplied);
    void resized() override;

private:
    void apply();

    AppController& app;
    std::function<void()> onApplied;
    Form form;
    juce::TextEditor stationName, genre, website, description, ffmpegPath;
    juce::ToggleButton isPublic { "Listar en directorios publicos (YP)" };
    juce::ToggleButton startWithWindows { "Iniciar RosaCaster con Windows" },
                       autoStream { "Comenzar a transmitir al abrir" },
                       restartOnCrash { "Reiniciar automaticamente si se cierra inesperadamente" },
                       preventSleep { "Impedir que el equipo entre en suspension" },
                       askOnClose { "Preguntar antes de cerrar" },
                       tray { "Minimizar a la bandeja del sistema" };
    juce::TextButton browseButton { "Buscar..." }, testButton { "Probar ffmpeg" }, applyButton { "Guardar opciones" },
                     openFolderButton { "Abrir carpeta de configuracion" },
                     exportButton { "Exportar respaldo (.zip)..." }, importButton { "Importar respaldo (.zip)..." };
    juce::Label backupHint;

    void exportBackup();
    void importBackup();
    void restoreFromZip (const juce::File&);
    juce::Label instanceLabel;
    juce::Viewport viewport;
    std::unique_ptr<juce::FileChooser> chooser;
};

//==============================================================================
class LogPanel : public GlassPanel, private juce::Timer
{
public:
    LogPanel();
    void resized() override;

private:
    void timerCallback() override;
    juce::TextEditor text;
    juce::TextButton clearButton { "Limpiar" }, openFolderButton { "Abrir carpeta del registro" };
    juce::Label pathLabel;
    juce::int64 lastIndex = 0;
};
} // namespace rosa
