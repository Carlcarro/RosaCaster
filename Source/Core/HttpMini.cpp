#include "HttpMini.h"

namespace rosa
{
juce::String HttpMini::basicAuth (const juce::String& user, const juce::String& password)
{
    return "Basic " + juce::Base64::toBase64 (user + ":" + password);
}

juce::String HttpMini::urlEncodeBytes (const juce::MemoryBlock& bytes)
{
    juce::String out;
    auto* p = static_cast<const juce::uint8*> (bytes.getData());
    for (size_t i = 0; i < bytes.getSize(); ++i)
    {
        auto c = p[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
            || c == '-' || c == '_' || c == '.' || c == '~')
            out << (char) c;
        else
            out << "%" << juce::String::toHexString ((int) c).paddedLeft ('0', 2).toUpperCase();
    }
    return out;
}

juce::String HttpMini::urlEncodeUtf8 (const juce::String& s)
{
    juce::MemoryBlock mb (s.toRawUTF8(), s.getNumBytesAsUTF8());
    return urlEncodeBytes (mb);
}

juce::String HttpMini::urlEncodeLatin1 (const juce::String& s)
{
    juce::MemoryBlock mb;
    for (auto t = s.getCharPointer(); ! t.isEmpty(); ++t)
    {
        auto c = (juce::juce_wchar) *t;
        const juce::uint8 b = c < 256 ? (juce::uint8) c : (juce::uint8) '?';
        mb.append (&b, 1);
    }
    return urlEncodeBytes (mb);
}

bool HttpMini::readHeaderBlock (juce::StreamingSocket& s, juce::String& out, int timeoutMs, int maxBytes)
{
    juce::MemoryBlock mb;
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    char c;
    while ((int) mb.getSize() < maxBytes)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (now > deadline) break;
        auto r = s.waitUntilReady (true, (int) (deadline - now));
        if (r <= 0) break;
        if (s.read (&c, 1, true) != 1) break;
        mb.append (&c, 1);
        auto n = mb.getSize();
        auto* d = static_cast<const char*> (mb.getData());
        if (n >= 4 && d[n - 4] == '\r' && d[n - 3] == '\n' && d[n - 2] == '\r' && d[n - 1] == '\n')
        {
            out = mb.toString();
            return true;
        }
        // Algunos servidores Shoutcast v1 responden solo "OK2\r\n..." o "invalid password\r\n"
        if (n >= 2 && d[n - 2] == '\r' && d[n - 1] == '\n')
        {
            auto sofar = mb.toString();
            if (sofar.startsWithIgnoreCase ("invalid password"))
            {
                out = sofar;
                return true;
            }
        }
    }
    out = mb.toString();
    return out.isNotEmpty();
}

HttpResult HttpMini::get (const juce::String& host, int port, const juce::String& path,
                          const juce::StringPairArray& extraHeaders, int timeoutMs)
{
    HttpResult r;
    juce::StreamingSocket s;
    if (! s.connect (host, port, timeoutMs))
    {
        r.error = "No se pudo conectar a " + host + ":" + juce::String (port);
        return r;
    }

    juce::String req;
    req << "GET " << path << " HTTP/1.0\r\n"
        << "Host: " << host << ":" << port << "\r\n"
        << "Connection: close\r\n";
    bool hasUA = false;
    for (auto& k : extraHeaders.getAllKeys())
    {
        req << k << ": " << extraHeaders[k] << "\r\n";
        hasUA = hasUA || k.equalsIgnoreCase ("User-Agent");
    }
    if (! hasUA)
        req << "User-Agent: Mozilla/5.0 (compatible; RosaCaster/" ROSACASTER_VERSION ")\r\n";
    req << "\r\n";

    if (s.write (req.toRawUTF8(), (int) req.getNumBytesAsUTF8()) < 0)
    {
        r.error = "Error al enviar la peticion";
        return r;
    }

    juce::String head;
    if (! readHeaderBlock (s, head, timeoutMs))
    {
        r.error = "Sin respuesta del servidor";
        return r;
    }

    auto lines = juce::StringArray::fromLines (head);
    r.statusLine = lines[0].trim();
    r.status = r.statusLine.fromFirstOccurrenceOf (" ", false, false).getIntValue();
    for (int i = 1; i < lines.size(); ++i)
        if (lines[i].contains (":"))
            r.headers.set (lines[i].upToFirstOccurrenceOf (":", false, false).trim().toLowerCase(),
                           lines[i].fromFirstOccurrenceOf (":", false, false).trim());

    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    char buf[4096];
    while (juce::Time::getMillisecondCounter() < deadline && r.body.getSize() < 4 * 1024 * 1024)
    {
        auto ready = s.waitUntilReady (true, 500);
        if (ready < 0) break;
        if (ready == 0) continue;
        auto n = s.read (buf, sizeof (buf), false);
        if (n <= 0) break;
        r.body.append (buf, (size_t) n);
    }
    return r;
}

HttpResult HttpMini::fetchUrl (const juce::String& url, int timeoutMs)
{
    HttpResult r;
    juce::URL u (url);
    if (url.startsWithIgnoreCase ("http://"))
    {
        auto rest = url.substring (7);
        auto hostPort = rest.upToFirstOccurrenceOf ("/", false, false);
        auto path = rest.fromFirstOccurrenceOf ("/", true, false);
        if (path.isEmpty()) path = "/";
        auto host = hostPort.upToFirstOccurrenceOf (":", false, false);
        int port = hostPort.contains (":") ? hostPort.fromFirstOccurrenceOf (":", false, false).getIntValue() : 80;
        return get (host, port, path, {}, timeoutMs);
    }

    // https u otros: usar la implementacion del sistema
    auto stream = u.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                           .withConnectionTimeoutMs (timeoutMs)
                                           .withStatusCode (&r.status));
    if (stream == nullptr)
    {
        r.error = "No se pudo abrir " + url;
        return r;
    }
    stream->readIntoMemoryBlock (r.body, 4 * 1024 * 1024);
    if (r.status == 0) r.status = 200;
    return r;
}
} // namespace rosa
