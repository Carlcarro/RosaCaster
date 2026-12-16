#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <memory>

namespace rosa
{
/**
    Proceso hijo con stdin y stdout conectados por tuberias.

    Se usa para los codificadores externos (ffmpeg, lame...): RosaCaster escribe
    PCM 16 bits por stdin y lee el audio comprimido por stdout. Cada encoder vive
    en su propio proceso, asi que un fallo del codificador no afecta al resto.
    stderr se lee en un hilo aparte y las ultimas lineas quedan disponibles.

    En Windows el hijo se asocia a un Job Object: si RosaCaster se cierra o se
    cae, el sistema termina tambien los codificadores (no quedan procesos huerfanos).
*/
class ChildProcessPipe
{
public:
    ChildProcessPipe();
    ~ChildProcessPipe();

    /** Inicia el comando (linea de comandos completa, con comillas donde haga falta). */
    bool start (const juce::String& commandLine, juce::String& error);

    /** Escribe todo el bloque (bloqueante). Devuelve false si la tuberia se cerro. */
    bool write (const void* data, int numBytes);

    /** Lee lo disponible (bloquea hasta que haya algo). Devuelve bytes leidos, 0 = fin, -1 = error. */
    int read (void* dest, int maxBytes);

    /** Cierra stdin (el hijo recibe EOF). */
    void closeStdin();

    /** Mata el proceso sin liberar recursos (seguro desde otro hilo: desbloquea read/write). */
    void terminate();

    /** Termina el proceso y libera todo. Llamar solo cuando nadie mas use read/write. */
    void kill();

    bool isRunning() const;

    /** Ultimas lineas que el proceso escribio en stderr. */
    juce::String getStderrTail() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

/** Pone comillas a un argumento si contiene espacios. */
juce::String quoteArg (const juce::String&);
} // namespace rosa
