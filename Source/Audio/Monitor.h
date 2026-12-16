#pragma once
#include <juce_audio_devices/juce_audio_devices.h>
#include <atomic>
#include <vector>

namespace rosa
{
/**
    Monitor: reproduce en una salida de audio lo mismo que va a los encoders
    (despues del DSP y los plugins), para escuchar el procesado sin el retardo
    del servidor.

    El audio se empuja desde el hilo de la fuente y se reproduce en el hilo de
    la tarjeta de salida. Si las frecuencias no coinciden se convierte con un
    interpolador, y pequenas diferencias de reloj se corrigen descartando o
    repitiendo bloques (inaudible en la practica para escucha de control).
*/
class MonitorOutput final : private juce::AudioIODeviceCallback
{
public:
    MonitorOutput();
    ~MonitorOutput() override;

    /** Nombres de las salidas disponibles (del tipo de dispositivo por defecto). */
    static juce::StringArray listOutputDevices();

    /** Abre la salida indicada. Vacio = apagar. Devuelve false y error si falla. */
    bool open (const juce::String& deviceName, juce::String& error);
    void close();
    bool isOpen() const noexcept { return running.load(); }
    juce::String getDeviceName() const { return openName; }

    /** Desde el hilo de audio de la fuente. Estereo, no bloquea. */
    void push (const float* left, const float* right, int numSamples, double sourceRate);

    void setGainDb (float db) noexcept { gain = juce::Decibels::decibelsToGain (db); }

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

    juce::AudioDeviceManager manager;
    juce::String openName;
    std::atomic<bool> running { false };
    std::atomic<double> outputRate { 0.0 };
    std::atomic<float> gain { 1.0f };

    // FIFO estereo entrelazado a la frecuencia de salida
    juce::AbstractFifo fifo { 1 << 16 };
    std::vector<float> ring;
    bool buffering = true;   // solo hilo de salida

    // Conversion de frecuencia (solo hilo de la fuente)
    juce::LagrangeInterpolator interpL, interpR;
    std::vector<float> convL, convR;
    double lastSourceRate = 0.0;
    bool primed = false;
};
} // namespace rosa
