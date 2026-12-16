#pragma once
#include "Core/Config.h"

namespace rosa
{
/**
    Obtiene el "ahora suena" desde texto manual, archivo de texto, XML o URL,
    aplica la plantilla y las reglas de post-proceso.
*/
class MetadataReader
{
public:
    explicit MetadataReader (const MetadataConfig& c) : config (c) {}

    /** Lee la fuente y devuelve el titulo final ("" = no enviar nada). Bloqueante (archivo/red). */
    juce::String read();

    /** Aplica la plantilla a un elemento XML: {ARTIST}, {TITLE}, {ALBUM}... o cualquier atributo/hijo. */
    static juce::String applyTemplate (const juce::String& templ, const juce::XmlElement& element);

    /** Post-proceso: limpiar, filtros de exclusion, prefijo/sufijo. */
    static juce::String postProcess (const MetadataConfig&, juce::String raw);

    juce::String getLastError() const { return lastError; }

private:
    juce::String readRaw();
    static juce::String readTextSmart (const juce::File&);
    static const juce::XmlElement* findElement (const juce::XmlElement& root, const juce::String& name);

    MetadataConfig config;
    juce::String lastError;
    juce::Time lastModified;
    juce::String cachedRaw;
};
} // namespace rosa
