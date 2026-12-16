#include "Monitor.h"

namespace rosa
{
MonitorOutput::MonitorOutput()
{
    ring.resize ((size_t) fifo.getTotalSize() * 2);
    convL.resize (16384);
    convR.resize (16384);
}

MonitorOutput::~MonitorOutput()
{
    close();
}

juce::StringArray MonitorOutput::listOutputDevices()
{
    juce::AudioDeviceManager tmp;
    tmp.initialise (0, 2, nullptr, false);
    juce::StringArray names;
    if (auto* type = tmp.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        names = type->getDeviceNames (false);
    }
    tmp.closeAudioDevice();
    return names;
}

bool MonitorOutput::open (const juce::String& deviceName, juce::String& error)
{
    close();
    if (deviceName.isEmpty())
        return true;

    auto err = manager.initialise (0, 2, nullptr, false, deviceName);
    if (err.isEmpty())
    {
        auto setup = manager.getAudioDeviceSetup();
        if (setup.outputDeviceName != deviceName)
        {
            setup.outputDeviceName = deviceName;
            setup.inputDeviceName = {};
            err = manager.setAudioDeviceSetup (setup, true);
        }
    }
    if (err.isEmpty() && manager.getCurrentAudioDevice() == nullptr)
        err = "No se pudo abrir " + deviceName;

    if (err.isNotEmpty())
    {
        error = err;
        manager.closeAudioDevice();
        return false;
    }

    openName = deviceName;
    manager.addAudioCallback (this);
    return true;
}

void MonitorOutput::close()
{
    manager.removeAudioCallback (this);
    manager.closeAudioDevice();
    running = false;
    openName = {};
}

void MonitorOutput::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    fifo.reset();
    buffering = true;
    outputRate = device->getCurrentSampleRate();
    running = true;
}

void MonitorOutput::audioDeviceStopped()
{
    running = false;
}

void MonitorOutput::push (const float* left, const float* right, int numSamples, double sourceRate)
{
    if (! running.load())
    {
        primed = false;
        return;
    }

    const double outRate = outputRate.load();
    if (outRate <= 0.0 || sourceRate <= 0.0)
        return;

    if (sourceRate != lastSourceRate || ! primed)
    {
        interpL.reset();
        interpR.reset();
        lastSourceRate = sourceRate;
        primed = true;
    }

    const float* outL = left;
    const float* outR = right;
    int n = numSamples;

    if (std::abs (sourceRate - outRate) > 0.5)
    {
        const double ratio = sourceRate / outRate;
        n = (int) (numSamples / ratio);
        if (n <= 0 || n > (int) convL.size())
            return;
        interpL.process (ratio, left, convL.data(), n, numSamples, 0);
        interpR.process (ratio, right, convR.data(), n, numSamples, 0);
        outL = convL.data();
        outR = convR.data();
    }

    // Si la salida va atrasada (FIFO casi lleno), descartar este bloque.
    if (fifo.getFreeSpace() < n)
        return;

    int s1, z1, s2, z2;
    fifo.prepareToWrite (n, s1, z1, s2, z2);
    for (int i = 0; i < z1; ++i)
    {
        ring[(size_t) (s1 + i) * 2]     = outL[i];
        ring[(size_t) (s1 + i) * 2 + 1] = outR[i];
    }
    for (int i = 0; i < z2; ++i)
    {
        ring[(size_t) (s2 + i) * 2]     = outL[z1 + i];
        ring[(size_t) (s2 + i) * 2 + 1] = outR[z1 + i];
    }
    fifo.finishedWrite (z1 + z2);
}

void MonitorOutput::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs,
                                                      int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOutputs; ++c)
        if (outputs[c] != nullptr)
            juce::FloatVectorOperations::clear (outputs[c], numSamples);

    if (numOutputs <= 0)
        return;

    // Mantener ~100 ms de colchon: si hay demasiado acumulado, saltar lo viejo.
    const int target = (int) (outputRate.load() * 0.1);
    const int ready = fifo.getNumReady();
    if (ready > target * 4)
        fifo.finishedRead (ready - target);

    // Tras un vacio, esperar a juntar el colchon completo antes de volver a sonar.
    if (buffering && fifo.getNumReady() < juce::jmax (target, numSamples))
        return;
    buffering = false;
    if (fifo.getNumReady() < numSamples)
    {
        buffering = true;
        return;
    }

    const float g = gain.load();
    float* l = outputs[0];
    float* r = numOutputs > 1 ? outputs[1] : nullptr;

    int s1, z1, s2, z2;
    fifo.prepareToRead (numSamples, s1, z1, s2, z2);
    auto copy = [&] (int start, int count, int offset)
    {
        for (int i = 0; i < count; ++i)
        {
            const float a = ring[(size_t) (start + i) * 2] * g;
            const float b = ring[(size_t) (start + i) * 2 + 1] * g;
            if (l != nullptr) l[offset + i] = r != nullptr ? a : 0.5f * (a + b);
            if (r != nullptr) r[offset + i] = b;
        }
    };
    copy (s1, z1, 0);
    copy (s2, z2, z1);
    fifo.finishedRead (z1 + z2);
}
} // namespace rosa
