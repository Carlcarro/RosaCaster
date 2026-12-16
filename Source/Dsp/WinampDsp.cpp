#include "WinampDsp.h"

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace rosa
{
#if JUCE_WINDOWS
namespace
{
    struct WaDspModule
    {
        char* description;
        HWND hwndParent;
        HINSTANCE hDllInstance;
        void (__cdecl* Config) (WaDspModule*);
        int  (__cdecl* Init) (WaDspModule*);
        int  (__cdecl* ModifySamples) (WaDspModule*, short* samples, int numSamples, int bps, int nch, int srate);
        void (__cdecl* Quit) (WaDspModule*);
        void* userData;
    };

    struct WaDspHeader
    {
        int version;
        char* description;
        WaDspModule* (__cdecl* getModule) (int);
    };

    using GetHeaderFn = WaDspHeader* (__cdecl*) (HWND);

    /** Ventana oculta que imita a la ventana principal que estos plugins esperan encontrar. */
    HWND getFakeHostWindow()
    {
        static HWND hwnd = []
        {
            WNDCLASSW wc {};
            wc.lpfnWndProc = DefWindowProcW;
            wc.hInstance = GetModuleHandleW (nullptr);
            wc.lpszClassName = L"Winamp v1.x";
            RegisterClassW (&wc);
            return CreateWindowExW (0, L"Winamp v1.x", L"RosaCaster", WS_POPUP, 0, 0, 0, 0,
                                    nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        }();
        return hwnd;
    }
}

struct WinampDspPlugin::Impl
{
    HMODULE dll = nullptr;
    WaDspModule* module = nullptr;
    bool initialised = false;

    ~Impl()
    {
        if (module != nullptr && initialised && module->Quit != nullptr)
            module->Quit (module);
        if (dll != nullptr)
            FreeLibrary (dll);
    }
};

static WaDspHeader* openHeader (const juce::File& f, HMODULE& dllOut, juce::String& error)
{
    dllOut = LoadLibraryW (f.getFullPathName().toWideCharPointer());
    if (dllOut == nullptr)
    {
       #if JUCE_64BIT
        error = "No se pudo cargar " + f.getFileName() + ". Los plugins Winamp DSP son de 32 bits: usa RosaCaster de 32 bits.";
       #else
        error = "No se pudo cargar " + f.getFileName();
       #endif
        return nullptr;
    }
    auto fn = reinterpret_cast<GetHeaderFn> (GetProcAddress (dllOut, "winampDSPGetHeader2"));
    if (fn == nullptr)
    {
        error = f.getFileName() + " no es un plugin Winamp DSP";
        FreeLibrary (dllOut);
        dllOut = nullptr;
        return nullptr;
    }
    auto* h = fn (getFakeHostWindow());
    if (h == nullptr || h->getModule == nullptr)
    {
        error = f.getFileName() + ": cabecera DSP invalida";
        FreeLibrary (dllOut);
        dllOut = nullptr;
        return nullptr;
    }
    return h;
}

bool WinampDspPlugin::looksLikeWinampDsp (const juce::File& f)
{
    HMODULE m = LoadLibraryExW (f.getFullPathName().toWideCharPointer(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (m == nullptr)
        return f.getFileName().startsWithIgnoreCase ("dsp_");
    const bool ok = GetProcAddress (m, "winampDSPGetHeader2") != nullptr;
    FreeLibrary (m);
    return ok;
}

juce::StringArray WinampDspPlugin::listModules (const juce::File& f, juce::String& error)
{
    juce::StringArray result;
    HMODULE dll = nullptr;
    if (auto* h = openHeader (f, dll, error))
    {
        for (int i = 0; i < 32; ++i)
        {
            auto* m = h->getModule (i);
            if (m == nullptr) break;
            result.add (juce::String (m->description != nullptr ? m->description : "Modulo"));
        }
        FreeLibrary (dll);
    }
    return result;
}

std::unique_ptr<WinampDspPlugin> WinampDspPlugin::load (const juce::File& f, int index, juce::String& error)
{
    std::unique_ptr<WinampDspPlugin> p (new WinampDspPlugin());
    p->impl = std::make_unique<Impl>();
    p->path = f;
    p->moduleIndex = index;

    auto* h = openHeader (f, p->impl->dll, error);
    if (h == nullptr)
        return nullptr;

    auto* m = h->getModule (index);
    if (m == nullptr)
    {
        error = "El modulo " + juce::String (index) + " no existe en " + f.getFileName();
        return nullptr;
    }

    m->hwndParent = getFakeHostWindow();
    m->hDllInstance = p->impl->dll;
    if (m->Init != nullptr && m->Init (m) != 0)
    {
        error = f.getFileName() + ": el modulo no se pudo iniciar";
        return nullptr;
    }
    p->impl->module = m;
    p->impl->initialised = true;
    p->name = juce::String (m->description != nullptr ? m->description : f.getFileNameWithoutExtension().toRawUTF8());
    return p;
}

WinampDspPlugin::~WinampDspPlugin() = default;

void WinampDspPlugin::prepare (double sr, int maxBlock)
{
    sampleRate = sr;
    // Margen extra: algunos DSP devuelven mas muestras de las recibidas
    pcm.assign ((size_t) maxBlock * 2 * 2, 0);
}

void WinampDspPlugin::process (juce::AudioBuffer<float>& buffer)
{
    auto* m = impl != nullptr ? impl->module : nullptr;
    if (m == nullptr || m->ModifySamples == nullptr)
        return;

    const int n = buffer.getNumSamples();
    if ((size_t) n * 2 * 2 > pcm.size())
        return;

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (buffer.getNumChannels() > 1 ? 1 : 0);
    for (int i = 0; i < n; ++i)
    {
        pcm[(size_t) i * 2]     = (short) juce::jlimit (-32768, 32767, juce::roundToInt (l[i] * 32767.0f));
        pcm[(size_t) i * 2 + 1] = (short) juce::jlimit (-32768, 32767, juce::roundToInt (r[i] * 32767.0f));
    }

    const int out = juce::jlimit (0, n, m->ModifySamples (m, pcm.data(), n, 16, 2, (int) sampleRate));

    for (int i = 0; i < n; ++i)
    {
        const bool valid = i < out;
        l[i] = valid ? pcm[(size_t) i * 2] / 32768.0f : 0.0f;
        r[i] = valid ? pcm[(size_t) i * 2 + 1] / 32768.0f : 0.0f;
    }
}

void WinampDspPlugin::showEditor()
{
    if (impl != nullptr && impl->module != nullptr && impl->module->Config != nullptr)
        impl->module->Config (impl->module);
}

#else
//==============================================================================
// Fuera de Windows los Winamp DSP no existen.
struct WinampDspPlugin::Impl {};

bool WinampDspPlugin::looksLikeWinampDsp (const juce::File&) { return false; }

juce::StringArray WinampDspPlugin::listModules (const juce::File&, juce::String& error)
{
    error = "Winamp DSP solo funciona en Windows";
    return {};
}

std::unique_ptr<WinampDspPlugin> WinampDspPlugin::load (const juce::File&, int, juce::String& error)
{
    error = "Winamp DSP solo funciona en Windows";
    return nullptr;
}

WinampDspPlugin::~WinampDspPlugin() = default;
void WinampDspPlugin::prepare (double sr, int) { sampleRate = sr; }
void WinampDspPlugin::process (juce::AudioBuffer<float>&) {}
void WinampDspPlugin::showEditor() {}
#endif
} // namespace rosa
