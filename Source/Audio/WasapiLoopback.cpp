#include "Sources.h"
#include "Core/Log.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <initguid.h>
 #include <mmdeviceapi.h>
 #include <audioclient.h>
 #include <functiondiscoverykeys_devpkey.h>
 #include <avrt.h>
#endif

namespace rosa
{
#if JUCE_WINDOWS
namespace
{
    template <typename T>
    struct ComPtr
    {
        T* p = nullptr;
        ~ComPtr() { reset(); }
        void reset() { if (p) { p->Release(); p = nullptr; } }
        T** operator&() { reset(); return &p; }
        T* operator->() const { return p; }
        explicit operator bool() const { return p != nullptr; }
    };

    struct ComInit
    {
        HRESULT hr;
        ComInit()  { hr = CoInitializeEx (nullptr, COINIT_MULTITHREADED); }
        ~ComInit() { if (SUCCEEDED (hr)) CoUninitialize(); }
    };

    juce::String getFriendlyName (IMMDevice* dev)
    {
        ComPtr<IPropertyStore> props;
        if (FAILED (dev->OpenPropertyStore (STGM_READ, &props)))
            return {};
        PROPVARIANT v;
        PropVariantInit (&v);
        juce::String name;
        if (SUCCEEDED (props->GetValue (PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR)
            name = juce::String (v.pwszVal);
        PropVariantClear (&v);
        return name;
    }

    juce::String getId (IMMDevice* dev)
    {
        LPWSTR id = nullptr;
        juce::String s;
        if (SUCCEEDED (dev->GetId (&id)) && id != nullptr)
        {
            s = juce::String (id);
            CoTaskMemFree (id);
        }
        return s;
    }
}

std::vector<LoopbackInput::DeviceInfo> LoopbackInput::listRenderDevices()
{
    std::vector<DeviceInfo> result;
    ComInit com;
    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator), (void**) &en)))
        return result;

    juce::String defaultId;
    {
        ComPtr<IMMDevice> def;
        if (SUCCEEDED (en->GetDefaultAudioEndpoint (eRender, eConsole, &def)))
            defaultId = getId (def.p);
    }

    ComPtr<IMMDeviceCollection> col;
    if (FAILED (en->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &col)))
        return result;

    UINT count = 0;
    col->GetCount (&count);
    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IMMDevice> dev;
        if (SUCCEEDED (col->Item (i, &dev)))
        {
            DeviceInfo d;
            d.id = getId (dev.p);
            d.name = getFriendlyName (dev.p);
            d.isDefault = (d.id == defaultId);
            result.push_back (d);
        }
    }
    return result;
}

bool LoopbackInput::start (Callback cb, juce::String& error)
{
    callback = std::move (cb);
    running = true;
    startedEvent.reset();
    thread = std::thread ([this] { run(); });
    startedEvent.wait (5000);
    if (! startOk)
    {
        error = startError.isNotEmpty() ? startError : juce::String ("No se pudo iniciar la captura loopback");
        stop();
        return false;
    }
    return true;
}

void LoopbackInput::stop()
{
    running = false;
    if (thread.joinable()) thread.join();
}

juce::String LoopbackInput::describe() const
{
    return "Loopback WASAPI: " + (deviceName.isNotEmpty() ? deviceName : juce::String ("dispositivo predeterminado"));
}

void LoopbackInput::run()
{
    ComInit com;
    auto fail = [this] (const juce::String& msg)
    {
        startError = msg;
        startOk = false;
        startedEvent.signal();
    };

    ComPtr<IMMDeviceEnumerator> en;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof (IMMDeviceEnumerator), (void**) &en)))
        return fail ("No se pudo acceder a los dispositivos de audio de Windows");

    ComPtr<IMMDevice> dev;
    HRESULT hr = deviceId.isNotEmpty() ? en->GetDevice (deviceId.toWideCharPointer(), &dev)
                                       : en->GetDefaultAudioEndpoint (eRender, eConsole, &dev);
    if (FAILED (hr))
        hr = en->GetDefaultAudioEndpoint (eRender, eConsole, &dev);
    if (FAILED (hr))
        return fail ("No se encontro el dispositivo de reproduccion");

    deviceName = getFriendlyName (dev.p);

    ComPtr<IAudioClient> client;
    if (FAILED (dev->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, (void**) &client)))
        return fail ("No se pudo abrir el dispositivo " + deviceName);

    WAVEFORMATEX* fmt = nullptr;
    if (FAILED (client->GetMixFormat (&fmt)) || fmt == nullptr)
        return fail ("No se pudo leer el formato del dispositivo");

    const int channels = fmt->nChannels;
    const double rate = fmt->nSamplesPerSec;
    const int bits = fmt->wBitsPerSample;
    bool isFloat = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
        isFloat = reinterpret_cast<WAVEFORMATEXTENSIBLE*> (fmt)->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    const int blockAlign = fmt->nBlockAlign;

    const REFERENCE_TIME bufferDuration = 2000000; // 200 ms
    hr = client->Initialize (AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, bufferDuration, 0, fmt, nullptr);
    CoTaskMemFree (fmt);
    if (FAILED (hr))
        return fail ("No se pudo iniciar loopback en " + deviceName + " (0x" + juce::String::toHexString ((int) hr) + ")");

    ComPtr<IAudioCaptureClient> capture;
    if (FAILED (client->GetService (__uuidof (IAudioCaptureClient), (void**) &capture)))
        return fail ("No se pudo obtener el servicio de captura");

    if (FAILED (client->Start()))
        return fail ("No se pudo arrancar la captura");

    DWORD taskIndex = 0;
    HANDLE task = AvSetMmThreadCharacteristicsW (L"Pro Audio", &taskIndex);

    startOk = true;
    startedEvent.signal();
    Log::info ("Fuente", "Capturando loopback de '" + deviceName + "' a " + juce::String (rate, 0) + " Hz, "
                         + juce::String (channels) + " canales");

    const int maxFrames = (int) rate; // 1 s
    juce::AudioBuffer<float> buf (2, maxFrames);

    // Reloj para rellenar con silencio: Windows no entrega paquetes cuando nada suena,
    // pero el servidor necesita recibir audio continuo.
    juce::int64 framesDelivered = 0;
    const double startMs = juce::Time::getMillisecondCounterHiRes();
    const int silenceChunk = (int) (rate / 100); // 10 ms

    while (running)
    {
        UINT32 packet = 0;
        bool gotAny = false;

        while (running && SUCCEEDED (capture->GetNextPacketSize (&packet)) && packet > 0)
        {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED (capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr)))
                break;

            const int n = juce::jmin ((int) frames, maxFrames);
            auto* l = buf.getWritePointer (0);
            auto* r = buf.getWritePointer (1);

            if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr)
            {
                buf.clear (0, n);
            }
            else
            {
                for (int i = 0; i < n; ++i)
                {
                    const auto* frame = data + (size_t) i * (size_t) blockAlign;
                    float s[2] = { 0.0f, 0.0f };
                    for (int c = 0; c < juce::jmin (2, channels); ++c)
                    {
                        if (isFloat && bits == 32)
                            s[c] = reinterpret_cast<const float*> (frame)[c];
                        else if (bits == 16)
                            s[c] = reinterpret_cast<const juce::int16*> (frame)[c] / 32768.0f;
                        else if (bits == 24)
                        {
                            auto* b = frame + c * 3;
                            const int v = (int) ((juce::uint32) b[0] << 8 | (juce::uint32) b[1] << 16 | (juce::uint32) b[2] << 24) >> 8;
                            s[c] = v / 8388608.0f;
                        }
                        else if (bits == 32)
                            s[c] = (float) (reinterpret_cast<const juce::int32*> (frame)[c] / 2147483648.0);
                    }
                    l[i] = s[0];
                    r[i] = channels > 1 ? s[1] : s[0];
                }
            }

            capture->ReleaseBuffer (frames);
            callback (buf.getArrayOfReadPointers(), 2, n, rate);
            framesDelivered += n;
            gotAny = true;
        }

        if (! gotAny)
        {
            const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - startMs;
            const auto expected = (juce::int64) (elapsedMs * rate / 1000.0);
            // Si vamos atrasados mas de 30 ms, no hay audio sonando: entregar silencio
            while (expected - framesDelivered > (juce::int64) (rate * 0.03))
            {
                buf.clear (0, silenceChunk);
                callback (buf.getArrayOfReadPointers(), 2, silenceChunk, rate);
                framesDelivered += silenceChunk;
            }
        }
        else
        {
            // Mientras llegan paquetes, el reloj lo marca la tarjeta: se resincroniza
            // la referencia para que el relleno solo actue cuando realmente no hay audio.
            const double elapsedMs = juce::Time::getMillisecondCounterHiRes() - startMs;
            framesDelivered = (juce::int64) (elapsedMs * rate / 1000.0);
        }

        Sleep (5);
    }

    client->Stop();
    if (task != nullptr)
        AvRevertMmThreadCharacteristics (task);
}

#else
//==============================================================================
std::vector<LoopbackInput::DeviceInfo> LoopbackInput::listRenderDevices() { return {}; }

bool LoopbackInput::start (Callback, juce::String& error)
{
    error = "La captura loopback (WASAPI) solo esta disponible en Windows";
    return false;
}

void LoopbackInput::stop() {}
juce::String LoopbackInput::describe() const { return "Loopback WASAPI (solo Windows)"; }
void LoopbackInput::run() {}
#endif
} // namespace rosa
