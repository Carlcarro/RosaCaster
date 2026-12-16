#include "Log.h"
#include <deque>

namespace rosa
{
namespace
{
    struct LogState
    {
        juce::CriticalSection lock;
        std::deque<Log::Entry> entries;
        juce::int64 firstIndex = 0;
        juce::File file;
        bool echo = false;
    };

    LogState& state()
    {
        static LogState s;
        return s;
    }

    constexpr size_t maxEntries = 2000;
}

juce::String Log::levelName (Level l)
{
    switch (l)
    {
        case Level::Info:    return "INFO";
        case Level::Warning: return "AVISO";
        case Level::Error:   return "ERROR";
    }
    return {};
}

void Log::add (Level level, const juce::String& source, const juce::String& text)
{
    auto& s = state();
    Entry e { juce::Time::getCurrentTime(), level, source, text };
    const auto line = e.time.formatted ("%Y-%m-%d %H:%M:%S") + " [" + levelName (level) + "] "
                      + source + ": " + text;

    const juce::ScopedLock sl (s.lock);
    s.entries.push_back (e);
    while (s.entries.size() > maxEntries)
    {
        s.entries.pop_front();
        ++s.firstIndex;
    }

    if (s.echo)
        std::printf ("%s\n", line.toRawUTF8()), std::fflush (stdout);

    if (s.file != juce::File())
        s.file.appendText (line + "\n", false, false, "\n");
}

juce::Array<Log::Entry> Log::getEntriesSince (juce::int64& lastSeenIndex)
{
    auto& s = state();
    const juce::ScopedLock sl (s.lock);
    juce::Array<Entry> result;
    auto start = juce::jmax (lastSeenIndex, s.firstIndex);
    const auto end = s.firstIndex + (juce::int64) s.entries.size();
    for (auto i = start; i < end; ++i)
        result.add (s.entries[(size_t) (i - s.firstIndex)]);
    lastSeenIndex = end;
    return result;
}

juce::File Log::getLogFile()
{
    auto& s = state();
    const juce::ScopedLock sl (s.lock);
    return s.file;
}

void Log::setLogFile (const juce::File& f)
{
    auto& s = state();
    const juce::ScopedLock sl (s.lock);
    s.file = f;
    if (f != juce::File())
    {
        f.getParentDirectory().createDirectory();
        // Rotar si supera 5 MB
        if (f.getSize() > 5 * 1024 * 1024)
            f.moveFileTo (f.withFileExtension (".old.log"));
    }
}

void Log::setEchoToStdout (bool b)
{
    auto& s = state();
    const juce::ScopedLock sl (s.lock);
    s.echo = b;
}
} // namespace rosa
