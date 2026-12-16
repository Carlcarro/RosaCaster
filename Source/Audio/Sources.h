#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <functional>
#include <atomic>
#include <thread>
#include <mutex>
#include <vector>
#include "Core/ChildProcessPipe.h"

namespace rosa
{


/** Origen de audio. Entrega bloques float (1 o 2 canales) desde su propio hilo. */
class AudioInput
{
public:
    using Callback = std::function<void (const float* const* channels, int numChannels, int numSamples, double sampleRate)>;

    virtual ~AudioInput() = default;
    virtual bool start (Callback, juce::String& error) = 0;
    virtual void stop() = 0;
    virtual juce::String describe() const = 0;
};

//==============================================================================
/** Tarjeta de sonido (WASAPI, WASAPI exclusivo, DirectSound o ASIO) a traves de JUCE. */
class DeviceInput final : public AudioInput, private juce::AudioIODeviceCallback
{
public:
    explicit DeviceInput (juce::AudioDeviceManager& m) : manager (m) {}
    ~DeviceInput() override { stop(); }

    bool start (Callback, juce::String& error) override;
    void stop() override;
    juce::String describe() const override;

private:
    void audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}

    juce::AudioDeviceManager& manager;
    Callback callback;
    double rate = 44100.0;
    bool registered = false;
};

//==============================================================================
/** Captura de lo que suena en un dispositivo de reproduccion (WASAPI loopback). Solo Windows. */
class LoopbackInput final : public AudioInput
{
public:
    struct DeviceInfo { juce::String id, name; bool isDefault = false; };
    static std::vector<DeviceInfo> listRenderDevices();

    explicit LoopbackInput (juce::String deviceId) : deviceId (std::move (deviceId)) {}
    ~LoopbackInput() override { stop(); }

    bool start (Callback, juce::String& error) override;
    void stop() override;
    juce::String describe() const override;

private:
    void run();
    juce::String deviceId, deviceName;
    Callback callback;
    std::thread thread;
    std::atomic<bool> running { false };
    juce::WaitableEvent startedEvent;
    juce::String startError;
    bool startOk = false;
};

//==============================================================================
/** Retransmision: decodifica una URL (Icecast/Shoutcast/HLS...) con ffmpeg. */
class NetworkInput final : public AudioInput
{
public:
    NetworkInput (juce::String url, int sampleRate, juce::String ffmpegPath)
        : url (std::move (url)), rate (sampleRate), ffmpeg (std::move (ffmpegPath)) {}
    ~NetworkInput() override { stop(); }

    bool start (Callback, juce::String& error) override;
    void stop() override;
    juce::String describe() const override { return "Stream: " + url; }

private:
    void run();
    juce::String url;
    int rate;
    juce::String ffmpeg;
    Callback callback;
    std::thread thread;
    std::atomic<bool> running { false };
    std::unique_ptr<ChildProcessPipe> process;
    std::mutex processLock;
};

//==============================================================================
/** Tono de prueba (1 kHz a -18 dBFS) con reloj de tiempo real. */
class ToneInput final : public AudioInput
{
public:
    explicit ToneInput (double sampleRate = 44100.0) : rate (sampleRate) {}
    ~ToneInput() override { stop(); }

    bool start (Callback, juce::String& error) override;
    void stop() override;
    juce::String describe() const override { return "Tono de prueba 1 kHz"; }

private:
    double rate;
    Callback callback;
    std::thread thread;
    std::atomic<bool> running { false };
};
} // namespace rosa
