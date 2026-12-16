#pragma once
#include <juce_core/juce_core.h>
#include <functional>

namespace rosa
{
/** Registro de eventos de la aplicacion (seguro entre hilos). */
class Log
{
public:
    enum class Level { Info, Warning, Error };

    struct Entry
    {
        juce::Time time;
        Level level;
        juce::String source;
        juce::String text;
    };

    static void info  (const juce::String& source, const juce::String& text) { add (Level::Info, source, text); }
    static void warn  (const juce::String& source, const juce::String& text) { add (Level::Warning, source, text); }
    static void error (const juce::String& source, const juce::String& text) { add (Level::Error, source, text); }

    static void add (Level, const juce::String& source, const juce::String& text);

    /** Devuelve las entradas nuevas desde el indice dado (para la UI). */
    static juce::Array<Entry> getEntriesSince (juce::int64& lastSeenIndex);

    /** Si se define, cada linea tambien se escribe a este archivo. */
    static void setLogFile (const juce::File&);
    static juce::File getLogFile();

    /** Si es true, tambien imprime en stdout (herramienta CLI). */
    static void setEchoToStdout (bool);

    static juce::String levelName (Level);
};
} // namespace rosa
