#include "ServerProtocol.h"
#include "Core/HttpMini.h"

namespace rosa
{
namespace
{
    juce::String normalisedMount (const juce::String& m)
    {
        auto s = m.trim();
        if (s.isEmpty()) s = "/stream";
        if (! s.startsWithChar ('/')) s = "/" + s;
        return s;
    }

    bool sendText (juce::StreamingSocket& s, const juce::String& text)
    {
        const auto n = (int) text.getNumBytesAsUTF8();
        return s.write (text.toRawUTF8(), n) == n;
    }

    juce::String headerSafe (const juce::String& s)
    {
        return s.removeCharacters ("\r\n");
    }

    juce::String explainHttpStatus (int status, const juce::String& line)
    {
        switch (status)
        {
            case 401: return "Usuario o contrasena incorrectos (401)";
            case 403: return "Acceso denegado: el punto de montaje ya esta en uso o no esta permitido (403)";
            case 404: return "Punto de montaje no encontrado (404)";
            case 405: return "El servidor no acepta este metodo (405)";
            default:  break;
        }
        return "Respuesta del servidor: " + line;
    }
}

//==============================================================================
bool ServerProtocol::connectSource (juce::StreamingSocket& sock, const EncoderConfig& cfg,
                                    const StationInfo& st, const StreamInfo& info, juce::String& error)
{
    const int timeout = 8000;

    if (cfg.server == ServerType::Icecast2)
    {
        auto tryMethod = [&] (bool usePut, int& statusOut) -> bool
        {
            sock.close();
            if (! sock.connect (cfg.host, cfg.port, timeout))
            {
                error = "No se puede conectar a " + cfg.host + ":" + juce::String (cfg.port)
                        + " (servidor apagado, puerto bloqueado o direccion incorrecta)";
                statusOut = 0;
                return false;
            }

            const auto mount = normalisedMount (cfg.mount);
            juce::String req;
            if (usePut)
                req << "PUT " << mount << " HTTP/1.1\r\n"
                    << "Host: " << cfg.host << ":" << cfg.port << "\r\n";
            else
                req << "SOURCE " << mount << " ICE/1.0\r\n";

            req << "Authorization: " << HttpMini::basicAuth (cfg.user.isNotEmpty() ? cfg.user : juce::String ("source"), cfg.password) << "\r\n"
                << "User-Agent: RosaCaster/" ROSACASTER_VERSION "\r\n"
                << "Content-Type: " << info.contentType << "\r\n"
                << "Ice-Name: " << headerSafe (st.name) << "\r\n"
                << "Ice-Description: " << headerSafe (st.description) << "\r\n"
                << "Ice-Genre: " << headerSafe (st.genre) << "\r\n"
                << "Ice-Url: " << headerSafe (st.url) << "\r\n"
                << "Ice-Public: " << (st.isPublic ? 1 : 0) << "\r\n"
                << "Ice-Bitrate: " << info.bitrateKbps << "\r\n"
                << "Ice-Audio-Info: ice-samplerate=" << info.sampleRate
                << ";ice-bitrate=" << info.bitrateKbps
                << ";ice-channels=" << info.channels << "\r\n";
            if (usePut)
                req << "Transfer-Encoding: identity\r\n"
                    << "Expect: 100-continue\r\n";
            req << "\r\n";

            if (! sendText (sock, req))
            {
                error = "Error al enviar la cabecera al servidor";
                statusOut = 0;
                return false;
            }

            juce::String head;
            if (! HttpMini::readHeaderBlock (sock, head, timeout))
            {
                error = "El servidor no respondio";
                statusOut = 0;
                return false;
            }

            auto line = juce::StringArray::fromLines (head)[0].trim();
            statusOut = line.fromFirstOccurrenceOf (" ", false, false).getIntValue();
            if (statusOut == 100 || statusOut == 200)
                return true;

            error = explainHttpStatus (statusOut, line);
            return false;
        };

        int status = 0;
        if (tryMethod (true, status))
            return true;

        // Icecast anterior a 2.4 no entiende PUT: se reintenta con el metodo SOURCE.
        if (status == 400 || status == 405 || status == 501)
        {
            if (tryMethod (false, status))
                return true;
        }
        sock.close();
        return false;
    }

    // ---------------- Shoutcast v1 / v2 (protocolo heredado, puerto + 1) ----------------
    sock.close();
    const int sourcePort = cfg.port + 1;
    if (! sock.connect (cfg.host, sourcePort, timeout))
    {
        error = "No se puede conectar a " + cfg.host + ":" + juce::String (sourcePort)
                + " (Shoutcast usa el puerto base + 1 para la fuente)";
        return false;
    }

    juce::String pass = cfg.password;
    if (cfg.server == ServerType::ShoutcastV2)
        pass << ":#" << cfg.streamId;

    if (! sendText (sock, pass + "\r\n"))
    {
        error = "Error al enviar la contrasena";
        return false;
    }

    juce::String reply;
    HttpMini::readHeaderBlock (sock, reply, timeout);
    if (! reply.startsWith ("OK"))
    {
        sock.close();
        if (reply.containsIgnoreCase ("invalid password"))
            error = "Contrasena incorrecta (Shoutcast)";
        else if (reply.containsIgnoreCase ("stream in use") || reply.containsIgnoreCase ("in use"))
            error = "El stream ya tiene una fuente conectada";
        else
            error = "Respuesta inesperada de Shoutcast: " + reply.trim().substring (0, 80);
        return false;
    }

    juce::String hdr;
    hdr << "content-type:" << info.contentType << "\r\n"
        << "icy-name:" << headerSafe (st.name) << "\r\n"
        << "icy-genre:" << headerSafe (st.genre) << "\r\n"
        << "icy-url:" << headerSafe (st.url) << "\r\n"
        << "icy-pub:" << (st.isPublic ? 1 : 0) << "\r\n"
        << "icy-br:" << info.bitrateKbps << "\r\n"
        << "\r\n";
    if (! sendText (sock, hdr))
    {
        error = "Error al enviar la cabecera a Shoutcast";
        return false;
    }
    return true;
}

//==============================================================================
bool ServerProtocol::updateMetadata (const EncoderConfig& cfg, const juce::String& song, juce::String& error)
{
    auto charset = cfg.metadataCharset;
    if (charset == MetadataCharset::Auto)
        charset = cfg.server == ServerType::ShoutcastV1 ? MetadataCharset::Latin1 : MetadataCharset::UTF8;

    const auto encoded = charset == MetadataCharset::Latin1 ? HttpMini::urlEncodeLatin1 (song)
                                                            : HttpMini::urlEncodeUtf8 (song);
    juce::StringPairArray headers;
    juce::String path;

    if (cfg.server == ServerType::Icecast2)
    {
        path << "/admin/metadata?mount=" << HttpMini::urlEncodeUtf8 (normalisedMount (cfg.mount))
             << "&mode=updinfo&song=" << encoded
             << "&charset=" << (charset == MetadataCharset::Latin1 ? "ISO-8859-1" : "UTF-8");
        headers.set ("Authorization", HttpMini::basicAuth (cfg.user.isNotEmpty() ? cfg.user : juce::String ("source"), cfg.password));
    }
    else
    {
        path << "/admin.cgi?";
        if (cfg.server == ServerType::ShoutcastV2)
            path << "sid=" << cfg.streamId << "&";
        path << "pass=" << HttpMini::urlEncodeUtf8 (cfg.password) << "&mode=updinfo&song=" << encoded;
    }

    auto r = HttpMini::get (cfg.host, cfg.port, path, headers, 5000);
    if (r.status == 0)
    {
        error = r.error;
        return false;
    }
    if (! r.ok())
    {
        error = "El servidor rechazo los metadatos: " + r.statusLine;
        return false;
    }
    return true;
}

//==============================================================================
ServerProtocol::Stats ServerProtocol::queryStats (const EncoderConfig& cfg)
{
    Stats st;

    if (cfg.server == ServerType::Icecast2)
    {
        auto r = HttpMini::get (cfg.host, cfg.port, "/status-json.xsl", {}, 4000);
        if (! r.ok()) return st;

        auto json = juce::JSON::parse (r.bodyAsString());
        auto source = json.getProperty ("icestats", {}).getProperty ("source", {});
        const auto mount = normalisedMount (cfg.mount);

        auto check = [&] (const juce::var& s)
        {
            auto listenUrl = s.getProperty ("listenurl", "").toString();
            if (listenUrl.endsWith (mount))
            {
                st.valid = true;
                st.listeners = (int) s.getProperty ("listeners", 0);
                st.peak = (int) s.getProperty ("listener_peak", 0);
            }
        };

        if (auto* arr = source.getArray())
            for (auto& s : *arr) check (s);
        else if (source.isObject())
            check (source);
        return st;
    }

    if (cfg.server == ServerType::ShoutcastV2)
    {
        auto r = HttpMini::get (cfg.host, cfg.port, "/stats?sid=" + juce::String (cfg.streamId), {}, 4000);
        if (! r.ok()) return st;
        if (auto xml = juce::parseXML (r.bodyAsString()))
        {
            st.valid = true;
            if (auto* e = xml->getChildByName ("CURRENTLISTENERS")) st.listeners = e->getAllSubText().getIntValue();
            if (auto* e = xml->getChildByName ("PEAKLISTENERS"))    st.peak      = e->getAllSubText().getIntValue();
        }
        return st;
    }

    // Shoutcast v1: /7.html -> "actuales,estado,pico,max,unicos,bitrate,titulo"
    auto r = HttpMini::get (cfg.host, cfg.port, "/7.html", {}, 4000);
    if (! r.ok()) return st;
    auto body = r.bodyAsString();
    auto csv = body.fromFirstOccurrenceOf ("<body>", false, true).upToFirstOccurrenceOf ("</body>", false, true);
    auto parts = juce::StringArray::fromTokens (csv, ",", "");
    if (parts.size() >= 3)
    {
        st.valid = true;
        st.listeners = parts[0].getIntValue();
        st.peak = parts[2].getIntValue();
    }
    return st;
}
} // namespace rosa
