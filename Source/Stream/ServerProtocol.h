#pragma once
#include "Core/Config.h"

namespace rosa
{
/** Protocolos de origen (source) de Icecast 2 y Shoutcast v1/v2. */
struct ServerProtocol
{
    struct StreamInfo
    {
        juce::String contentType;
        int bitrateKbps = 128;
        int sampleRate = 44100;
        int channels = 2;
    };

    /** Conecta y negocia como fuente. Si devuelve true, el socket queda listo para enviar audio. */
    static bool connectSource (juce::StreamingSocket&, const EncoderConfig&, const StationInfo&,
                               const StreamInfo&, juce::String& error);

    /** Actualiza el titulo actual (metadatos ICY) por la interfaz de administracion del servidor. */
    static bool updateMetadata (const EncoderConfig&, const juce::String& song, juce::String& error);

    struct Stats
    {
        bool valid = false;
        int listeners = 0;
        int peak = 0;
    };

    /** Consulta oyentes actuales y pico. */
    static Stats queryStats (const EncoderConfig&);
};
} // namespace rosa
