#include "MetadataReader.h"
#include "Core/HttpMini.h"

namespace rosa
{
juce::String MetadataReader::readTextSmart (const juce::File& f)
{
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb))
        return {};

    auto* d = static_cast<const juce::uint8*> (mb.getData());
    const auto n = mb.getSize();

    // UTF-16 con BOM (algunos automatizadores lo usan)
    if (n >= 2 && ((d[0] == 0xFF && d[1] == 0xFE) || (d[0] == 0xFE && d[1] == 0xFF)))
        return juce::String::createStringFromData (d, (int) n);

    // UTF-8 valido (con o sin BOM)
    if (juce::CharPointer_UTF8::isValidString (reinterpret_cast<const char*> (d), (int) n))
        return juce::String::createStringFromData (d, (int) n);

    // Si no es UTF-8, asumir Windows-1252 / Latin-1 (tipico en Windows en espanol)
    juce::String s;
    s.preallocateBytes (n * 2);
    for (size_t i = 0; i < n; ++i)
        s += juce::String::charToString ((juce::juce_wchar) d[i]);
    return s;
}

const juce::XmlElement* MetadataReader::findElement (const juce::XmlElement& root, const juce::String& name)
{
    if (name.isEmpty() || root.hasTagName (name))
        return &root;
    for (auto* c : root.getChildIterator())
        if (auto* found = findElement (*c, name))
            return found;
    return nullptr;
}

juce::String MetadataReader::applyTemplate (const juce::String& templ, const juce::XmlElement& e)
{
    juce::String out;
    int i = 0;
    while (i < templ.length())
    {
        auto open = templ.indexOfChar (i, '{');
        if (open < 0) { out << templ.substring (i); break; }
        auto close = templ.indexOfChar (open, '}');
        if (close < 0) { out << templ.substring (i); break; }

        out << templ.substring (i, open);
        auto key = templ.substring (open + 1, close).trim();

        juce::String value;
        // Atributo (sin distinguir mayusculas) o elemento hijo
        for (int a = 0; a < e.getNumAttributes(); ++a)
            if (e.getAttributeName (a).equalsIgnoreCase (key))
                value = e.getAttributeValue (a);
        if (value.isEmpty())
            for (auto* c : e.getChildIterator())
                if (c->getTagName().equalsIgnoreCase (key))
                    value = c->getAllSubText();

        out << value.trim();
        i = close + 1;
    }
    return out;
}

juce::String MetadataReader::postProcess (const MetadataConfig& c, juce::String s)
{
    s = s.replaceCharacters ("\r\n\t", "   ").trim();
    while (s.contains ("  ")) s = s.replace ("  ", " ");
    // Si la plantilla deja separadores colgando (ej. " - " sin artista)
    s = s.trimCharactersAtStart ("-|/ ").trimCharactersAtEnd ("-|/ ");

    if (s.isNotEmpty())
    {
        auto ignores = juce::StringArray::fromTokens (c.ignoreIfContains, ";", "");
        ignores.trim();
        ignores.removeEmptyStrings();
        for (auto& w : ignores)
            if (s.containsIgnoreCase (w))
            {
                s = {};
                break;
            }
    }

    if (s.isEmpty())
        return c.textWhenEmpty.trim();

    return (c.prefix + s + c.suffix).trim();
}

juce::String MetadataReader::readRaw()
{
    lastError = {};
    switch (config.mode)
    {
        case MetadataConfig::Mode::None:
            return {};

        case MetadataConfig::Mode::Manual:
            return config.manualText;

        case MetadataConfig::Mode::TextFile:
        {
            juce::File f (config.filePath);
            if (! f.existsAsFile()) { lastError = "No existe el archivo " + config.filePath; return cachedRaw; }
            auto mod = f.getLastModificationTime();
            if (mod == lastModified && cachedRaw.isNotEmpty())
                return cachedRaw;
            auto text = readTextSmart (f);
            if (config.firstLineOnly)
            {
                auto lines = juce::StringArray::fromLines (text);
                lines.removeEmptyStrings (true);
                text = lines[0];
            }
            lastModified = mod;
            cachedRaw = text;
            return text;
        }

        case MetadataConfig::Mode::XmlFile:
        {
            juce::File f (config.filePath);
            if (! f.existsAsFile()) { lastError = "No existe el archivo " + config.filePath; return cachedRaw; }
            auto mod = f.getLastModificationTime();
            if (mod == lastModified && cachedRaw.isNotEmpty())
                return cachedRaw;
            auto xml = juce::parseXML (readTextSmart (f));
            if (xml == nullptr)
            {
                // El automatizador puede estar escribiendo el archivo: se usa el valor anterior.
                lastError = "XML invalido o incompleto";
                return cachedRaw;
            }
            auto* el = findElement (*xml, config.xmlElement);
            if (el == nullptr) { lastError = "No se encontro el elemento <" + config.xmlElement + ">"; return {}; }
            lastModified = mod;
            cachedRaw = applyTemplate (config.templateText, *el);
            return cachedRaw;
        }

        case MetadataConfig::Mode::Url:
        {
            auto r = HttpMini::fetchUrl (config.url, 4000);
            if (! r.ok()) { lastError = r.error.isNotEmpty() ? r.error : r.statusLine; return cachedRaw; }
            auto text = r.bodyAsString();
            if (auto xml = juce::parseXML (text))
            {
                if (auto* el = findElement (*xml, config.xmlElement))
                    text = applyTemplate (config.templateText, *el);
            }
            else if (config.firstLineOnly)
            {
                auto lines = juce::StringArray::fromLines (text);
                lines.removeEmptyStrings (true);
                text = lines[0];
            }
            cachedRaw = text;
            return text;
        }
    }
    return {};
}

juce::String MetadataReader::read()
{
    return postProcess (config, readRaw());
}
} // namespace rosa
