#include "Codecs.h"
#include "Core/ChildProcessPipe.h"

namespace rosa
{
juce::String Codecs::findFfmpeg (const juce::String& configured)
{
    if (configured.isNotEmpty() && juce::File::isAbsolutePath (configured) && juce::File (configured).existsAsFile())
        return configured;

    auto exeDir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
   #if JUCE_WINDOWS
    const char* name = "ffmpeg.exe";
   #else
    const char* name = "ffmpeg";
   #endif
    for (auto f : { exeDir.getChildFile (name), exeDir.getChildFile ("encoders").getChildFile (name) })
        if (f.existsAsFile())
            return f.getFullPathName();

    return configured.isNotEmpty() ? configured : juce::String ("ffmpeg");
}

EncoderCommand Codecs::build (const EncoderConfig& c, double inRate, int inCh, const juce::String& ffmpeg)
{
    EncoderCommand r;
    const int br = juce::jlimit (8, 512, c.bitrateKbps);
    int sr = c.sampleRate > 0 ? c.sampleRate : (int) inRate;
    const int ch = juce::jlimit (1, 2, c.channels);

    juce::String codecArgs, format;
    switch (c.codec)
    {
        case Codec::MP3:
            codecArgs = "-c:a libmp3lame -b:a " + juce::String (br) + "k";
            format = "mp3";
            r.contentType = "audio/mpeg";
            break;
        case Codec::AAC:
            codecArgs = "-c:a aac -b:a " + juce::String (br) + "k";
            format = "adts";
            r.contentType = "audio/aac";
            break;
        case Codec::HEAAC:
            // Requiere un ffmpeg compilado con libfdk_aac (no viene en las compilaciones publicas).
            codecArgs = "-c:a libfdk_aac -profile:a aac_he" + juce::String (ch == 2 && br <= 48 ? "_v2" : "")
                        + " -b:a " + juce::String (br) + "k";
            format = "adts";
            r.contentType = "audio/aacp";
            break;
        case Codec::OggVorbis:
            codecArgs = "-c:a libvorbis -b:a " + juce::String (br) + "k";
            format = "ogg";
            r.contentType = "audio/ogg";
            r.supportsIcyMetadata = false;
            break;
        case Codec::Opus:
            sr = 48000; // Opus siempre trabaja a 48 kHz
            codecArgs = "-c:a libopus -b:a " + juce::String (br) + "k -application audio";
            format = "ogg";
            r.contentType = "audio/ogg";
            r.supportsIcyMetadata = false;
            break;
        case Codec::FLAC:
            codecArgs = "-c:a flac -compression_level 5";
            format = "ogg";
            r.contentType = "audio/ogg";
            r.supportsIcyMetadata = false;
            break;
        case Codec::Custom:
            break;
    }

    r.outputSampleRate = sr;

    if (c.codec == Codec::Custom)
    {
        auto cmd = c.customCommand;
        cmd = cmd.replace ("{FFMPEG}", quoteArg (ffmpeg))
                 .replace ("{INRATE}", juce::String ((int) inRate))
                 .replace ("{INCH}", juce::String (inCh))
                 .replace ("{SR}", juce::String (sr))
                 .replace ("{CH}", juce::String (ch))
                 .replace ("{BR}", juce::String (br));
        r.commandLine = cmd;
        r.contentType = c.customContentType.isNotEmpty() ? c.customContentType : juce::String ("audio/mpeg");
        r.supportsIcyMetadata = ! r.contentType.containsIgnoreCase ("ogg");
        return r;
    }

    juce::String cmd;
    cmd << quoteArg (ffmpeg)
        << " -hide_banner -loglevel error"
        << " -f s16le -ar " << (int) inRate << " -ac " << inCh << " -i pipe:0"
        << " -vn -ar " << sr << " -ac " << ch
        << " " << codecArgs
        << " -flush_packets 1 -f " << format << " pipe:1";
    r.commandLine = cmd;
    return r;
}
} // namespace rosa
