#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <vector>

namespace rosa
{
//==============================================================================
/** Datos de la emisora que se envian al servidor (nombre, genero, web...). */
struct StationInfo
{
    juce::String name        { "Rosa.FM 107.5" };
    juce::String genre       { "Variado" };
    juce::String url         { "" };
    juce::String description { "La de la musica bonita" };
    bool isPublic = false;

    std::unique_ptr<juce::XmlElement> toXml (const juce::String& tag) const;
    void fromXml (const juce::XmlElement*);
};

//==============================================================================
enum class ServerType { Icecast2 = 0, ShoutcastV1, ShoutcastV2 };
enum class Codec { MP3 = 0, AAC, HEAAC, OggVorbis, Opus, FLAC, Custom };
enum class MetadataCharset { Auto = 0, UTF8, Latin1 };

juce::String serverTypeName (ServerType);
juce::String codecName (Codec);

/** Configuracion de una salida: codificacion + servidor de destino. */
struct EncoderConfig
{
    juce::String id;               // identificador unico (no cambia)
    juce::String name { "Nuevo encoder" };
    bool enabled = true;

    // Codificacion
    Codec codec = Codec::MP3;
    int bitrateKbps = 128;
    int sampleRate = 44100;
    int channels = 2;
    juce::String customCommand;    // solo Codec::Custom
    juce::String customContentType { "audio/mpeg" };

    // Servidor
    ServerType server = ServerType::Icecast2;
    juce::String host { "localhost" };
    int port = 8000;
    juce::String mount { "/stream" };   // Icecast
    juce::String user { "source" };     // Icecast
    juce::String password;
    int streamId = 1;                   // Shoutcast v2 (SID)

    bool sendMetadata = true;
    MetadataCharset metadataCharset = MetadataCharset::Auto;
    int reconnectDelaySeconds = 5;

    bool overrideStation = false;
    StationInfo station;

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement&);
    juce::String describeTarget() const;
};

//==============================================================================
/** Origen de la senal. */
struct SourceConfig
{
    enum class Type { Device = 0, Loopback, Network, TestTone };

    Type type = Type::Loopback;
    juce::String deviceStateXml;      // estado de juce::AudioDeviceManager (WASAPI/ASIO/DirectSound)
    juce::String loopbackDeviceId;    // id del dispositivo de reproduccion (vacio = predeterminado)
    juce::String networkUrl;          // retransmision / transcodificacion
    int networkSampleRate = 44100;
    juce::String monitorDeviceName;   // salida para escuchar lo procesado (vacio = apagado)

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement*);
};

//==============================================================================
struct EqBand
{
    enum class Kind { LowShelf = 0, Peak, HighShelf };
    Kind kind = Kind::Peak;
    float frequency = 1000.0f;
    float gainDb = 0.0f;
    float q = 0.707f;
};

struct PluginEntry
{
    juce::String format;      // "VST3", "VST2", "WinampDSP"
    juce::String path;        // ruta del archivo .vst3 / .dll
    juce::String identifier;  // id de JUCE para VST3 (puede estar vacio)
    int moduleIndex = 0;      // Winamp DSP: indice del modulo dentro del dll
    bool bypassed = false;
    juce::String stateBase64; // estado (chunk) guardado del plugin
    juce::String displayName;
};

struct DspConfig
{
    float inputGainDb = 0.0f;
    float outputGainDb = 0.0f;

    bool eqEnabled = false;
    std::array<EqBand, 5> eqBands {{
        { EqBand::Kind::LowShelf,  80.0f,    0.0f, 0.707f },
        { EqBand::Kind::Peak,      250.0f,   0.0f, 1.0f },
        { EqBand::Kind::Peak,      1000.0f,  0.0f, 1.0f },
        { EqBand::Kind::Peak,      4000.0f,  0.0f, 1.0f },
        { EqBand::Kind::HighShelf, 10000.0f, 0.0f, 0.707f },
    }};

    bool compEnabled = false;
    float compThresholdDb = -18.0f;
    float compRatio = 3.0f;
    float compAttackMs = 10.0f;
    float compReleaseMs = 200.0f;
    float compMakeupDb = 4.0f;

    bool limiterEnabled = true;
    float limiterCeilingDb = -1.0f;
    float limiterReleaseMs = 100.0f;

    /** Si es true, los plugins van ANTES del EQ/compresor nativo. */
    bool pluginsFirst = false;

    std::vector<PluginEntry> plugins;

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement*);
};

//==============================================================================
/** De donde se lee el titulo/artista actual. */
struct MetadataConfig
{
    enum class Mode { None = 0, Manual, TextFile, XmlFile, Url };

    Mode mode = Mode::TextFile;
    juce::String manualText;
    juce::String filePath;
    bool firstLineOnly = true;
    juce::String xmlElement { "TRACK" };              // elemento a buscar en el XML
    juce::String templateText { "{ARTIST} - {TITLE}" };
    juce::String url;
    int pollMs = 2000;

    juce::String prefix, suffix;
    juce::String ignoreIfContains;   // lista separada por ';' (ej: "jingle;cortina")
    juce::String textWhenEmpty;      // si queda vacio o se ignora, se envia esto (vacio = no enviar)

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement*);
};

//==============================================================================
struct ScheduleEntry
{
    bool enabled = true;
    int daysMask = 0x7f;     // bit 0 = domingo ... bit 6 = sabado
    int startMinutes = 8 * 60;
    int stopMinutes = 12 * 60;
    juce::String encoderId;  // vacio = todos los encoders habilitados
};

struct AppOptions
{
    bool startWithWindows = false;
    bool startStreamingOnLaunch = false;
    bool restartOnCrash = true;
    bool preventSleep = true;
    bool askOnClose = true;
    bool minimizeToTray = false;
    juce::String instanceName { "Principal" };
    juce::String ffmpegPath;   // vacio = buscar ffmpeg.exe junto al programa o en el PATH
};

//==============================================================================
struct AppConfig
{
    StationInfo station;
    SourceConfig source;
    DspConfig dsp;
    std::vector<EncoderConfig> encoders;
    MetadataConfig metadata;
    std::vector<ScheduleEntry> schedule;
    bool schedulerEnabled = false;
    AppOptions options;

    std::unique_ptr<juce::XmlElement> toXml() const;
    void fromXml (const juce::XmlElement&);

    bool load (const juce::File&);
    bool save (const juce::File&) const;

    /** Carpeta de configuracion de una instancia: %APPDATA%\RosaCaster\<instancia>\ */
    static juce::File getInstanceDirectory (const juce::String& instanceName);
};

juce::String makeUniqueId();
} // namespace rosa
