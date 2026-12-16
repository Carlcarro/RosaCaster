#include "Backup.h"

namespace rosa::Backup
{
juce::String suggestedFileName (const juce::String& instanceName)
{
    const auto now = juce::Time::getCurrentTime();
    return "RosaCaster-" + juce::File::createLegalFileName (instanceName) + "-"
         + now.formatted ("%Y-%m-%d_%H%M") + ".zip";
}

bool createZip (const juce::File& configFile, const juce::String& instanceName,
                const juce::File& destination, juce::String& error)
{
    if (! configFile.existsAsFile())
    {
        error = "No existe la configuracion: " + configFile.getFullPathName();
        return false;
    }

    const juce::String readme =
        "Respaldo de RosaCaster\r\n"
        "======================\r\n\r\n"
        "Instancia: " + instanceName + "\r\n"
        "Fecha:     " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S") + "\r\n"
        "Version:   " ROSACASTER_VERSION "\r\n\r\n"
        "Contiene config.xml con la fuente, el DSP, la lista de plugins con sus ajustes,\r\n"
        "los encoders (con sus contrasenas), los metadatos, el programador y las opciones.\r\n\r\n"
        "Para restaurarlo: RosaCaster > Opciones > Importar respaldo (.zip).\r\n\r\n"
        "Nota: los plugins Winamp DSP (por ejemplo Stereo Tool) guardan sus propios\r\n"
        "ajustes fuera de RosaCaster. Respalde tambien sus presets desde el propio plugin.\r\n\r\n"
        "Guarde este archivo en un lugar seguro: incluye las contrasenas de los servidores.\r\n";

    juce::ZipFile::Builder builder;
    builder.addFile (configFile, 9, "config.xml");
    builder.addEntry (new juce::MemoryInputStream (readme.toRawUTF8(), readme.getNumBytesAsUTF8(), true),
                      9, "LEEME.txt", juce::Time::getCurrentTime());

    destination.getParentDirectory().createDirectory();
    juce::TemporaryFile tmp (destination);
    {
        juce::FileOutputStream out (tmp.getFile());
        if (! out.openedOk())
        {
            error = "No se puede escribir en " + destination.getFullPathName();
            return false;
        }
        if (! builder.writeToStream (out, nullptr))
        {
            error = "Error al crear el archivo .zip";
            return false;
        }
    }
    if (! tmp.overwriteTargetFileWithTemporary())
    {
        error = "No se pudo guardar " + destination.getFullPathName();
        return false;
    }
    return true;
}

std::unique_ptr<juce::XmlElement> readConfigFromZip (const juce::File& zipFile, juce::String& error)
{
    juce::ZipFile zip (zipFile);
    if (zip.getNumEntries() == 0)
    {
        error = zipFile.getFileName() + " no es un archivo .zip valido";
        return nullptr;
    }

    // Se acepta config.xml en la raiz o dentro de una carpeta.
    const juce::ZipFile::ZipEntry* entry = nullptr;
    for (int i = 0; i < zip.getNumEntries(); ++i)
    {
        auto* e = zip.getEntry (i);
        if (e != nullptr && juce::File::createFileWithoutCheckingPath (e->filename).getFileName().equalsIgnoreCase ("config.xml"))
        {
            entry = e;
            break;
        }
    }
    if (entry == nullptr)
    {
        error = zipFile.getFileName() + " no contiene config.xml (no es un respaldo de RosaCaster)";
        return nullptr;
    }

    std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*entry));
    if (in == nullptr)
    {
        error = "No se pudo leer config.xml dentro del .zip";
        return nullptr;
    }

    auto xml = juce::parseXML (in->readEntireStreamAsString());
    if (xml == nullptr || ! xml->hasTagName ("ROSACASTER"))
    {
        error = "El config.xml del respaldo esta danado o no es de RosaCaster";
        return nullptr;
    }
    return xml;
}
} // namespace rosa::Backup
