#pragma once
#include <juce_core/juce_core.h>

namespace rosa
{
/**
    Respaldo de la configuracion en un archivo .zip:
        config.xml   la configuracion completa de la instancia
                     (fuente, DSP, plugins con sus ajustes, encoders, metadatos,
                     programador y opciones)
        LEEME.txt    que contiene y como restaurarlo
*/
namespace Backup
{
    /** Nombre sugerido: RosaCaster-<instancia>-AAAA-MM-DD_HHMM.zip */
    juce::String suggestedFileName (const juce::String& instanceName);

    /** Crea el .zip en destination a partir del config.xml indicado. */
    bool createZip (const juce::File& configFile, const juce::String& instanceName,
                    const juce::File& destination, juce::String& error);

    /** Lee y valida el config.xml de un respaldo. Devuelve el XML o nullptr y error. */
    std::unique_ptr<juce::XmlElement> readConfigFromZip (const juce::File& zipFile, juce::String& error);
}
} // namespace rosa
