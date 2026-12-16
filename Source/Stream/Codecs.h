#pragma once
#include "Core/Config.h"

namespace rosa
{
/** Construye la linea de comandos del codificador externo y el Content-Type. */
struct EncoderCommand
{
    juce::String commandLine;
    juce::String contentType;
    int outputSampleRate = 44100;
    bool supportsIcyMetadata = true;   // false para Ogg (el titulo va dentro del stream)
};

struct Codecs
{
    /** Ruta de ffmpeg: la configurada, la que esta junto al .exe, o "ffmpeg" del PATH. */
    static juce::String findFfmpeg (const juce::String& configured);

    /**
        Placeholders validos en el comando personalizado:
        {FFMPEG} {INRATE} {INCH} {SR} {CH} {BR}
        La entrada siempre es PCM 16 bits con signo, little-endian, entrelazado, por stdin.
        La salida debe ir a stdout.
    */
    static EncoderCommand build (const EncoderConfig&, double inputSampleRate, int inputChannels,
                                 const juce::String& ffmpegPath);
};
} // namespace rosa
