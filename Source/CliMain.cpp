// RosaCasterCli: herramienta de prueba sin interfaz.
// Uso:
//   RosaCasterCli --config archivo.xml [--seconds N] [--tone]
//   RosaCasterCli --icecast host:port/mount --password X [--codec mp3|aac|ogg|opus|flac]
//                 [--bitrate 128] [--seconds 30] [--title "Artista - Titulo"] [--source tone|loopback|URL] [--rate 48000]
#include <juce_events/juce_events.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Audio/AudioEngine.h"
#include "Core/Log.h"
#include "Stream/Codecs.h"

using namespace rosa;

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::ArgumentList args (argc, argv);
    Log::setEchoToStdout (true);

    AppConfig cfg;
    int seconds = args.getValueForOption ("--seconds").getIntValue();
    if (seconds <= 0) seconds = 20;

    if (args.containsOption ("--config"))
    {
        if (! cfg.load (juce::File (args.getValueForOption ("--config"))))
        {
            std::fprintf (stderr, "No se pudo leer la configuracion\n");
            return 1;
        }
    }
    else
    {
        EncoderConfig e;
        e.id = makeUniqueId();
        e.name = "Prueba";
        auto target = args.getValueForOption ("--icecast");
        if (target.isNotEmpty())
        {
            e.server = ServerType::Icecast2;
            e.host = target.upToFirstOccurrenceOf (":", false, false);
            e.port = target.fromFirstOccurrenceOf (":", false, false).upToFirstOccurrenceOf ("/", false, false).getIntValue();
            e.mount = target.fromFirstOccurrenceOf ("/", true, false);
        }
        auto sc = args.getValueForOption ("--shoutcast");
        if (sc.isNotEmpty())
        {
            e.server = args.containsOption ("--v2") ? ServerType::ShoutcastV2 : ServerType::ShoutcastV1;
            e.host = sc.upToFirstOccurrenceOf (":", false, false);
            e.port = sc.fromFirstOccurrenceOf (":", false, false).getIntValue();
        }
        e.password = args.getValueForOption ("--password");
        e.bitrateKbps = args.containsOption ("--bitrate") ? args.getValueForOption ("--bitrate").getIntValue() : 128;
        auto codec = args.getValueForOption ("--codec").toLowerCase();
        if (codec == "aac")  e.codec = Codec::AAC;
        if (codec == "ogg")  e.codec = Codec::OggVorbis;
        if (codec == "opus") e.codec = Codec::Opus;
        if (codec == "flac") e.codec = Codec::FLAC;
        cfg.encoders.push_back (e);

        auto src = args.getValueForOption ("--source");
        if (src.isEmpty() || src == "tone") cfg.source.type = SourceConfig::Type::TestTone;
        else if (src == "loopback")         cfg.source.type = SourceConfig::Type::Loopback;
        else { cfg.source.type = SourceConfig::Type::Network; cfg.source.networkUrl = src; }
        if (args.containsOption ("--rate"))
            cfg.source.networkSampleRate = args.getValueForOption ("--rate").getIntValue();

        cfg.metadata.mode = MetadataConfig::Mode::Manual;
        cfg.metadata.manualText = args.containsOption ("--title") ? args.getValueForOption ("--title")
                                                                  : juce::String ("RosaCaster - Prueba de transmision");
        if (args.containsOption ("--metafile"))
        {
            auto f = args.getValueForOption ("--metafile");
            cfg.metadata.mode = f.endsWithIgnoreCase (".xml") ? MetadataConfig::Mode::XmlFile : MetadataConfig::Mode::TextFile;
            cfg.metadata.filePath = f;
            cfg.metadata.pollMs = 500;
        }
    }

    auto ffmpeg = Codecs::findFfmpeg (cfg.options.ffmpegPath);
    AudioEngine engine;
    engine.getDsp().setNativeConfig (cfg.dsp);
    engine.getDsp().restorePlugins (cfg.dsp.plugins);
    engine.setMetadataConfig (cfg.metadata);

    juce::String err;
    if (! engine.startSource (cfg.source, ffmpeg, err))
    {
        std::fprintf (stderr, "Error de fuente: %s\n", err.toRawUTF8());
        return 2;
    }

    engine.setEncoders (cfg.encoders, cfg.station, ffmpeg);
    engine.startStreaming();

    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) seconds * 1000;
    while (juce::Time::getMillisecondCounter() < end)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1000);
        auto lv = engine.getAndResetLevels();
        for (auto& v : engine.getEncoderViews())
            std::printf ("[%s] estado=%d %s | enviados=%lld bytes | %.0f kbps | oyentes=%d | nivel=%.1f dB\n",
                         v.config.name.toRawUTF8(), (int) v.status.state, v.status.message.toRawUTF8(),
                         (long long) v.status.bytesSent, v.status.kbps, v.status.listeners,
                         juce::Decibels::gainToDecibels (juce::jmax (lv.peakL, lv.peakR)));
        std::fflush (stdout);
    }

    engine.stopStreaming();
    return 0;
}
