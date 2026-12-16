#include "ChildProcessPipe.h"
#include <thread>
#include <mutex>

#if JUCE_WINDOWS
 #include <windows.h>
#else
 #include <unistd.h>
 #include <signal.h>
 #include <sys/wait.h>
 #include <fcntl.h>
 #include <cerrno>
#endif

namespace rosa
{
juce::String quoteArg (const juce::String& s)
{
    if (s.containsAnyOf (" \t") && ! s.startsWithChar ('"'))
        return "\"" + s + "\"";
    return s;
}

struct ChildProcessPipe::Impl
{
    mutable std::mutex tailLock;
    juce::String stderrTail;
    std::thread stderrThread;
    std::atomic<bool> running { false };

    void appendStderr (const char* data, int n)
    {
        std::lock_guard<std::mutex> l (tailLock);
        stderrTail << juce::String::fromUTF8 (data, n);
        if (stderrTail.length() > 4000)
            stderrTail = stderrTail.getLastCharacters (2000);
    }

#if JUCE_WINDOWS
    HANDLE process = nullptr;
    HANDLE job = nullptr;
    HANDLE stdinWrite = nullptr;
    HANDLE stdoutRead = nullptr;
    HANDLE stderrRead = nullptr;

    bool start (const juce::String& cmd, juce::String& error)
    {
        SECURITY_ATTRIBUTES sa {};
        sa.nLength = sizeof (sa);
        sa.bInheritHandle = TRUE;

        HANDLE inRead = nullptr, outWrite = nullptr, errWrite = nullptr;

        if (! CreatePipe (&inRead, &stdinWrite, &sa, 1 << 16)
            || ! CreatePipe (&stdoutRead, &outWrite, &sa, 1 << 16)
            || ! CreatePipe (&stderrRead, &errWrite, &sa, 1 << 12))
        {
            error = "No se pudieron crear las tuberias";
            return false;
        }

        // Nuestros extremos no se heredan
        SetHandleInformation (stdinWrite, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation (stdoutRead, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation (stderrRead, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si {};
        si.cb = sizeof (si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput = inRead;
        si.hStdOutput = outWrite;
        si.hStdError = errWrite;

        PROCESS_INFORMATION pi {};
        auto wide = cmd.toWideCharPointer();
        std::wstring mutableCmd (wide);

        job = CreateJobObjectW (nullptr, nullptr);
        if (job != nullptr)
        {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION info {};
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject (job, JobObjectExtendedLimitInformation, &info, sizeof (info));
        }

        const BOOL ok = CreateProcessW (nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW | CREATE_SUSPENDED,
                                        nullptr, nullptr, &si, &pi);
        CloseHandle (inRead);
        CloseHandle (outWrite);
        CloseHandle (errWrite);

        if (! ok)
        {
            error = "No se pudo iniciar el codificador (error " + juce::String ((int) GetLastError())
                    + "). Revisa la ruta de ffmpeg.";
            return false;
        }

        if (job != nullptr)
            AssignProcessToJobObject (job, pi.hProcess);

        ResumeThread (pi.hThread);
        CloseHandle (pi.hThread);
        process = pi.hProcess;
        running = true;

        stderrThread = std::thread ([this]
        {
            char buf[512];
            DWORD n = 0;
            while (ReadFile (stderrRead, buf, sizeof (buf), &n, nullptr) && n > 0)
                appendStderr (buf, (int) n);
        });
        return true;
    }

    bool write (const void* data, int numBytes)
    {
        auto* p = static_cast<const char*> (data);
        while (numBytes > 0)
        {
            DWORD written = 0;
            if (stdinWrite == nullptr || ! WriteFile (stdinWrite, p, (DWORD) numBytes, &written, nullptr))
                return false;
            p += written;
            numBytes -= (int) written;
        }
        return true;
    }

    int read (void* dest, int maxBytes)
    {
        DWORD n = 0;
        if (stdoutRead == nullptr)
            return -1;
        if (! ReadFile (stdoutRead, dest, (DWORD) maxBytes, &n, nullptr))
            return GetLastError() == ERROR_BROKEN_PIPE ? 0 : -1;
        return (int) n;
    }

    void closeStdin()
    {
        if (stdinWrite != nullptr) { CloseHandle (stdinWrite); stdinWrite = nullptr; }
    }

    void kill()
    {
        closeStdin();
        if (process != nullptr)
        {
            TerminateProcess (process, 1);
            WaitForSingleObject (process, 3000);
            CloseHandle (process);
            process = nullptr;
        }
        if (stdoutRead != nullptr) { CloseHandle (stdoutRead); stdoutRead = nullptr; }
        if (stderrThread.joinable()) stderrThread.join();
        if (stderrRead != nullptr) { CloseHandle (stderrRead); stderrRead = nullptr; }
        if (job != nullptr) { CloseHandle (job); job = nullptr; }
        running = false;
    }

    void terminate()
    {
        if (process != nullptr)
            TerminateProcess (process, 1);
    }

    bool isRunning() const
    {
        if (process == nullptr) return false;
        DWORD code = 0;
        return GetExitCodeProcess (process, &code) && code == STILL_ACTIVE;
    }
#else
    pid_t pid = -1;
    int inFd = -1, outFd = -1, errFd = -1;

    bool start (const juce::String& cmd, juce::String& error)
    {
        signal (SIGPIPE, SIG_IGN);
        int inPipe[2], outPipe[2], errPipe[2];
        if (pipe (inPipe) != 0 || pipe (outPipe) != 0 || pipe (errPipe) != 0)
        {
            error = "No se pudieron crear las tuberias";
            return false;
        }

        pid = fork();
        if (pid < 0)
        {
            error = "fork() fallo";
            return false;
        }

        if (pid == 0)
        {
            setpgid (0, 0);   // grupo propio: al terminar se mata todo el arbol
            dup2 (inPipe[0], 0);
            dup2 (outPipe[1], 1);
            dup2 (errPipe[1], 2);
            for (int fd : { inPipe[0], inPipe[1], outPipe[0], outPipe[1], errPipe[0], errPipe[1] })
                close (fd);
            const auto full = "exec " + cmd;
            execl ("/bin/sh", "sh", "-c", full.toRawUTF8(), (char*) nullptr);
            _exit (127);
        }

        close (inPipe[0]);
        close (outPipe[1]);
        close (errPipe[1]);
        inFd = inPipe[1];
        outFd = outPipe[0];
        errFd = errPipe[0];
        running = true;

        stderrThread = std::thread ([this]
        {
            char buf[512];
            for (;;)
            {
                auto n = ::read (errFd, buf, sizeof (buf));
                if (n <= 0) break;
                appendStderr (buf, (int) n);
            }
        });
        return true;
    }

    bool write (const void* data, int numBytes)
    {
        auto* p = static_cast<const char*> (data);
        while (numBytes > 0)
        {
            if (inFd < 0) return false;
            auto n = ::write (inFd, p, (size_t) numBytes);
            if (n < 0)
            {
                if (errno == EINTR) continue;
                return false;
            }
            p += n;
            numBytes -= (int) n;
        }
        return true;
    }

    int read (void* dest, int maxBytes)
    {
        for (;;)
        {
            if (outFd < 0) return -1;
            auto n = ::read (outFd, dest, (size_t) maxBytes);
            if (n < 0 && errno == EINTR) continue;
            return (int) n;
        }
    }

    void closeStdin()
    {
        if (inFd >= 0) { close (inFd); inFd = -1; }
    }

    void kill()
    {
        closeStdin();
        if (pid > 0)
        {
            ::kill (-pid, SIGKILL);
            ::kill (pid, SIGKILL);
            int status = 0;
            waitpid (pid, &status, 0);
            pid = -1;
        }
        if (outFd >= 0) { close (outFd); outFd = -1; }
        if (stderrThread.joinable()) stderrThread.join();
        if (errFd >= 0) { close (errFd); errFd = -1; }
        running = false;
    }

    void terminate()
    {
        if (pid > 0)
        {
            ::kill (-pid, SIGKILL);
            ::kill (pid, SIGKILL);
        }
    }

    bool isRunning() const
    {
        if (pid <= 0) return false;
        int status = 0;
        return waitpid (pid, &status, WNOHANG) == 0;
    }
#endif
};

ChildProcessPipe::ChildProcessPipe() : impl (std::make_unique<Impl>()) {}
ChildProcessPipe::~ChildProcessPipe() { impl->kill(); }

bool ChildProcessPipe::start (const juce::String& cmd, juce::String& error) { return impl->start (cmd, error); }
bool ChildProcessPipe::write (const void* d, int n)                         { return impl->write (d, n); }
int  ChildProcessPipe::read (void* d, int n)                                { return impl->read (d, n); }
void ChildProcessPipe::closeStdin()                                         { impl->closeStdin(); }
void ChildProcessPipe::kill()                                               { impl->kill(); }
void ChildProcessPipe::terminate()                                          { impl->terminate(); }
bool ChildProcessPipe::isRunning() const                                    { return impl->isRunning(); }

juce::String ChildProcessPipe::getStderrTail() const
{
    std::lock_guard<std::mutex> l (impl->tailLock);
    return impl->stderrTail;
}
} // namespace rosa
