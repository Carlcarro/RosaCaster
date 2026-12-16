#pragma once
#include <juce_core/juce_core.h>

namespace rosa
{
/** Cliente HTTP minimo (texto plano) para administracion de Icecast/Shoutcast. */
struct HttpResult
{
    int status = 0;          // 0 = no hubo conexion
    juce::String statusLine;
    juce::StringPairArray headers;
    juce::MemoryBlock body;
    juce::String error;

    juce::String bodyAsString() const { return body.toString(); }
    bool ok() const { return status >= 200 && status < 300; }
};

struct HttpMini
{
    static HttpResult get (const juce::String& host, int port, const juce::String& pathAndQuery,
                           const juce::StringPairArray& extraHeaders = {}, int timeoutMs = 5000);

    /** Lee una URL completa (http). Para https en Windows usa el sistema (WinINet). */
    static HttpResult fetchUrl (const juce::String& url, int timeoutMs = 5000);

    static juce::String basicAuth (const juce::String& user, const juce::String& password);

    /** Codifica para query string (RFC 3986) a partir de bytes ya convertidos. */
    static juce::String urlEncodeBytes (const juce::MemoryBlock& bytes);
    static juce::String urlEncodeUtf8 (const juce::String& s);
    static juce::String urlEncodeLatin1 (const juce::String& s);

    /** Lee cabeceras HTTP del socket hasta "\r\n\r\n". */
    static bool readHeaderBlock (juce::StreamingSocket&, juce::String& out, int timeoutMs, int maxBytes = 16384);
};
} // namespace rosa
