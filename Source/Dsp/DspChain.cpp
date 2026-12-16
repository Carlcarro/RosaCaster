#include "DspChain.h"
#include "Vst2Host.h"
#include "WinampDsp.h"
#include "PluginWindow.h"
#include "Core/Log.h"

namespace rosa
{
//==============================================================================
/** Envoltura para plugins cargados por JUCE (VST3). */
class JucePluginWrapper final : public ChainPlugin
{
public:
    JucePluginWrapper (std::unique_ptr<juce::AudioPluginInstance> p, juce::String fmt, juce::String file)
        : instance (std::move (p)), formatName (std::move (fmt)), filePath (std::move (file))
    {
        // Intentar estereo entrada/salida
        auto layout = instance->getBusesLayout();
        if (layout.inputBuses.size() > 0 && layout.outputBuses.size() > 0)
        {
            juce::AudioProcessor::BusesLayout stereo;
            stereo.inputBuses.add (juce::AudioChannelSet::stereo());
            stereo.outputBuses.add (juce::AudioChannelSet::stereo());
            for (int i = 1; i < layout.inputBuses.size(); ++i)  stereo.inputBuses.add (juce::AudioChannelSet::disabled());
            for (int i = 1; i < layout.outputBuses.size(); ++i) stereo.outputBuses.add (juce::AudioChannelSet::disabled());
            instance->setBusesLayout (stereo);
        }
    }

    ~JucePluginWrapper() override
    {
        closeEditor();
        instance->releaseResources();
    }

    juce::String getName() const override       { return instance->getName(); }
    juce::String getFormatName() const override { return formatName; }
    juce::String getPath() const override        { return filePath; }
    juce::String getIdentifier() const           { return instance->getPluginDescription().createIdentifierString(); }

    void prepare (double sr, int bs) override
    {
        instance->releaseResources();
        instance->setRateAndBufferSizeDetails (sr, bs);
        instance->prepareToPlay (sr, bs);
        work.setSize (juce::jmax (2, instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels()), bs);
    }

    void release() override { instance->releaseResources(); }

    void process (juce::AudioBuffer<float>& buffer) override
    {
        const int n = buffer.getNumSamples();
        if (n > work.getNumSamples()) return;

        const int numCh = work.getNumChannels();
        for (int c = 0; c < numCh; ++c)
        {
            if (c < buffer.getNumChannels()) work.copyFrom (c, 0, buffer, c, 0, n);
            else work.clear (c, 0, n);
        }

        juce::AudioBuffer<float> view (work.getArrayOfWritePointers(), numCh, n);
        midi.clear();
        instance->processBlock (view, midi);

        const int outCh = instance->getTotalNumOutputChannels();
        if (outCh == 1)
        {
            buffer.copyFrom (0, 0, view, 0, 0, n);
            if (buffer.getNumChannels() > 1) buffer.copyFrom (1, 0, view, 0, 0, n);
        }
        else
        {
            for (int c = 0; c < juce::jmin (buffer.getNumChannels(), outCh); ++c)
                buffer.copyFrom (c, 0, view, c, 0, n);
        }
    }

    int getLatencySamples() const override { return instance->getLatencySamples(); }

    bool hasEditor() const override { return true; }

    void showEditor() override
    {
        if (window == nullptr)
        {
            juce::Component* content = nullptr;
            if (instance->hasEditor())
                content = instance->createEditorIfNeeded();
            if (content == nullptr)
                content = new juce::GenericAudioProcessorEditor (*instance);
            if (content->getWidth() == 0)
                content->setSize (500, 400);

            const bool resizable = dynamic_cast<juce::AudioProcessorEditor*> (content) != nullptr
                                   && static_cast<juce::AudioProcessorEditor*> (content)->isResizable();
            window = std::make_unique<PluginWindow> (getName() + "  [" + formatName + "]", content, resizable);
            window->onClose = [this] { juce::MessageManager::callAsync ([this] { closeEditor(); }); };
        }
        window->setVisible (true);
        window->toFront (true);
    }

    void closeEditor() override
    {
        if (window != nullptr)
        {
            if (auto* ed = instance->getActiveEditor())
                instance->editorBeingDeleted (ed);
            window.reset();
        }
    }

    juce::MemoryBlock getState() override
    {
        juce::MemoryBlock mb;
        instance->getStateInformation (mb);
        return mb;
    }

    void setState (const juce::MemoryBlock& mb) override
    {
        if (mb.getSize() > 0)
            instance->setStateInformation (mb.getData(), (int) mb.getSize());
    }

private:
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::String formatName, filePath;
    juce::AudioBuffer<float> work;
    juce::MidiBuffer midi;
    std::unique_ptr<PluginWindow> window;
};

//==============================================================================
DspChain::DspChain()
{
    juce::addDefaultFormatsToManager (formatManager);
}

DspChain::~DspChain()
{
    clearPlugins();
}

void DspChain::prepare (double sr, int bs)
{
    // Preparar plugins fuera del bloqueo de audio no es posible si ya estan en la cadena,
    // asi que se toma el bloqueo: el audio queda sin procesar unos milisegundos.
    const juce::ScopedLock sl (lock);
    sampleRate = sr;
    maxBlock = juce::jmax (64, bs);
    spec = { sr, (juce::uint32) maxBlock, 2 };

    for (auto& ch : eq)
        for (auto& f : ch)
            f.prepare ({ sr, (juce::uint32) maxBlock, 1 });

    compressor.prepare (spec);
    inGain.reset (sr, 0.05);
    outGain.reset (sr, 0.05);
    makeupGain.reset (sr, 0.05);
    chunkBuffer.setSize (2, maxBlock);
    diagIn.setSize (2, maxBlock);

    for (auto& p : plugins)
        p->prepare (sr, maxBlock);

    prepared = true;
    updateEqCoefficients();
    setNativeConfig (config);
}

void DspChain::updateEqCoefficients()
{
    using C = juce::dsp::IIR::Coefficients<float>;
    for (size_t i = 0; i < config.eqBands.size(); ++i)
    {
        const auto& b = config.eqBands[i];
        const float f = juce::jlimit (20.0f, (float) (sampleRate * 0.45), b.frequency);
        const float q = juce::jlimit (0.1f, 10.0f, b.q);
        const float g = juce::Decibels::decibelsToGain (b.gainDb);
        C::Ptr c;
        switch (b.kind)
        {
            case EqBand::Kind::LowShelf:  c = C::makeLowShelf (sampleRate, f, q, g); break;
            case EqBand::Kind::HighShelf: c = C::makeHighShelf (sampleRate, f, q, g); break;
            case EqBand::Kind::Peak:      c = C::makePeakFilter (sampleRate, f, q, g); break;
        }
        for (auto& ch : eq)
            *ch[i].coefficients = *c;
    }
}

void DspChain::setNativeConfig (const DspConfig& c)
{
    const juce::ScopedLock sl (lock);
    auto pluginsBackup = std::move (config.plugins);
    config = c;
    config.plugins = std::move (pluginsBackup);

    inGain.setTargetValue (juce::Decibels::decibelsToGain (c.inputGainDb));
    outGain.setTargetValue (juce::Decibels::decibelsToGain (c.outputGainDb));
    makeupGain.setTargetValue (juce::Decibels::decibelsToGain (c.compMakeupDb));

    compressor.setThreshold (c.compThresholdDb);
    compressor.setRatio (juce::jmax (1.0f, c.compRatio));
    compressor.setAttack (juce::jmax (0.1f, c.compAttackMs));
    compressor.setRelease (juce::jmax (1.0f, c.compReleaseMs));

    limiterCeiling = juce::Decibels::decibelsToGain (juce::jlimit (-20.0f, 0.0f, c.limiterCeilingDb));
    limiterReleaseCoef = 1.0f - std::exp (-1.0f / (float) (sampleRate * juce::jmax (1.0f, c.limiterReleaseMs) / 1000.0));

    if (prepared)
        updateEqCoefficients();
}

void DspChain::process (juce::AudioBuffer<float>& buffer)
{
    // El hilo de mensajes solo retiene este bloqueo por microsegundos
    // (los plugins se crean, preparan y destruyen fuera de el).
    const juce::ScopedLock sl (lock);
    if (! prepared)
        return;

    const int total = buffer.getNumSamples();
    for (int start = 0; start < total; start += maxBlock)
        processChunk (buffer, start, juce::jmin (maxBlock, total - start));
}

void DspChain::processChunk (juce::AudioBuffer<float>& buffer, int start, int num)
{
    juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 2, start, num);
    juce::dsp::AudioBlock<float> block (view);

    inGain.applyGain (view, num);

    if (config.pluginsFirst)
    {
        processPlugins (view);
        processNative (block);
    }
    else
    {
        processNative (block);
        processPlugins (view);
    }

    outGain.applyGain (view, num);

    if (config.limiterEnabled)
        processLimiter (block);
}

void DspChain::processNative (juce::dsp::AudioBlock<float>& block)
{
    if (config.eqEnabled)
    {
        for (size_t ch = 0; ch < 2; ++ch)
        {
            auto single = block.getSingleChannelBlock (ch);
            juce::dsp::ProcessContextReplacing<float> ctx (single);
            for (auto& f : eq[ch])
                f.process (ctx);
        }
    }

    if (config.compEnabled)
    {
        juce::dsp::ProcessContextReplacing<float> ctx (block);
        compressor.process (ctx);
        for (size_t i = 0; i < block.getNumSamples(); ++i)
        {
            const float g = makeupGain.getNextValue();
            block.getChannelPointer (0)[i] *= g;
            block.getChannelPointer (1)[i] *= g;
        }
    }
}

void DspChain::processLimiter (juce::dsp::AudioBlock<float>& block)
{
    auto* l = block.getChannelPointer (0);
    auto* r = block.getChannelPointer (1);
    for (size_t i = 0; i < block.getNumSamples(); ++i)
    {
        const float peak = juce::jmax (std::abs (l[i]), std::abs (r[i]));
        const float target = peak > limiterCeiling ? limiterCeiling / peak : 1.0f;
        if (target < limiterGain)
            limiterGain = target;                                   // ataque instantaneo
        else
            limiterGain += (target - limiterGain) * limiterReleaseCoef; // liberacion suave
        l[i] = juce::jlimit (-limiterCeiling, limiterCeiling, l[i] * limiterGain);
        r[i] = juce::jlimit (-limiterCeiling, limiterCeiling, r[i] * limiterGain);
    }
}

void DspChain::processPlugins (juce::AudioBuffer<float>& view)
{
    const int n = view.getNumSamples();
    for (auto& p : plugins)
    {
        if (p->bypassed.load())
            continue;

        // Copia de la entrada para medir cuanto cambia el audio este plugin
        if (n <= diagIn.getNumSamples())
        {
            diagIn.copyFrom (0, 0, view, 0, 0, n);
            diagIn.copyFrom (1, 0, view, 1, 0, n);
        }

        p->process (view);

        auto& st = p->stats;
        st.blocks.fetch_add (1);
        st.samples.fetch_add (n);
        st.lastProcessMs = juce::Time::getMillisecondCounter();
        if (n <= diagIn.getNumSamples())
        {
            float in = 0, out = 0, diff = 0;
            for (int c = 0; c < 2; ++c)
            {
                const float* a = diagIn.getReadPointer (c);
                const float* b = view.getReadPointer (c);
                for (int i = 0; i < n; ++i)
                {
                    in += a[i] * a[i];
                    out += b[i] * b[i];
                    const float d = b[i] - a[i];
                    diff += d * d;
                }
            }
            st.inSumSq = st.inSumSq.load() + in * 0.5f;
            st.outSumSq = st.outSumSq.load() + out * 0.5f;
            st.diffSumSq = st.diffSumSq.load() + diff * 0.5f;
            st.windowSamples.fetch_add (n);
        }
    }
}

//==============================================================================
int DspChain::getNumPlugins() const
{
    const juce::ScopedLock sl (lock);
    return (int) plugins.size();
}

ChainPlugin* DspChain::getPlugin (int i) const
{
    const juce::ScopedLock sl (lock);
    return juce::isPositiveAndBelow (i, (int) plugins.size()) ? plugins[(size_t) i].get() : nullptr;
}

void DspChain::addPlugin (std::unique_ptr<ChainPlugin> p)
{
    if (p == nullptr) return;
    p->prepare (sampleRate, maxBlock);   // preparado antes de entrar a la cadena
    Log::info ("DSP", "En la cadena: " + p->getName() + " [" + p->getFormatName() + "] " + p->getPath()
                      + " | latencia " + juce::String (p->getLatencySamples()) + " muestras a " + juce::String (sampleRate, 0) + " Hz");
    const juce::ScopedLock sl (lock);
    plugins.push_back (std::move (p));
}

void DspChain::removePlugin (int i)
{
    std::unique_ptr<ChainPlugin> removed;
    {
        const juce::ScopedLock sl (lock);
        if (! juce::isPositiveAndBelow (i, (int) plugins.size())) return;
        removed = std::move (plugins[(size_t) i]);
        plugins.erase (plugins.begin() + i);
    }
    removed.reset();   // se destruye fuera del bloqueo
}

void DspChain::movePlugin (int from, int to)
{
    const juce::ScopedLock sl (lock);
    const int n = (int) plugins.size();
    if (! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n) || from == to) return;
    auto p = std::move (plugins[(size_t) from]);
    plugins.erase (plugins.begin() + from);
    plugins.insert (plugins.begin() + to, std::move (p));
}

void DspChain::clearPlugins()
{
    std::vector<std::unique_ptr<ChainPlugin>> old;
    {
        const juce::ScopedLock sl (lock);
        old.swap (plugins);
    }
    old.clear();
}

int DspChain::getTotalLatencySamples() const
{
    const juce::ScopedLock sl (lock);
    int total = 0;
    for (auto& p : plugins)
        total += p->getLatencySamples();
    return total;
}

//==============================================================================
std::unique_ptr<ChainPlugin> DspChain::loadPluginFile (const juce::File& file, int winampModule, juce::String& error)
{
    PluginEntry e;
    e.path = file.getFullPathName();
    e.moduleIndex = winampModule;

    if (file.hasFileExtension (".vst3"))
        e.format = "VST3";
    else if (WinampDspPlugin::looksLikeWinampDsp (file))
        e.format = "WinampDSP";
    else
        e.format = "VST2";

    return createPlugin (e, error);
}

std::unique_ptr<ChainPlugin> DspChain::createPlugin (const PluginEntry& e, juce::String& error)
{
    std::unique_ptr<ChainPlugin> result;
    const juce::File file (e.path);

    if (! file.exists())
    {
        error = "No existe: " + e.path;
        return nullptr;
    }

    if (e.format == "VST3")
    {
        juce::AudioPluginFormat* vst3 = nullptr;
        for (auto* f : formatManager.getFormats())
            if (f->getName() == "VST3")
                vst3 = f;
        if (vst3 == nullptr)
        {
            error = "Formato VST3 no disponible";
            return nullptr;
        }

        juce::OwnedArray<juce::PluginDescription> types;
        vst3->findAllTypesForFile (types, e.path);
        if (types.isEmpty())
        {
            error = file.getFileName() + ": no se encontraron plugins (puede ser de otra arquitectura 32/64 bits)";
            return nullptr;
        }

        const juce::PluginDescription* chosen = types[0];
        for (auto* t : types)
            if (e.identifier.isNotEmpty() && t->createIdentifierString() == e.identifier)
                chosen = t;

        juce::String err;
        auto inst = formatManager.createPluginInstance (*chosen, sampleRate, maxBlock, err);
        if (inst == nullptr)
        {
            error = file.getFileName() + ": " + err;
            return nullptr;
        }
        result = std::make_unique<JucePluginWrapper> (std::move (inst), "VST3", e.path);
    }
    else if (e.format == "WinampDSP")
    {
        result = WinampDspPlugin::load (file, e.moduleIndex, error);
    }
    else
    {
        result = Vst2Plugin::load (file, error);
    }

    if (result == nullptr)
        return nullptr;

    result->bypassed = e.bypassed;

    if (e.stateBase64.isNotEmpty())
    {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding (e.stateBase64))
        {
            result->prepare (sampleRate, maxBlock);
            result->setState (mb);
        }
    }
    return result;
}

std::vector<PluginEntry> DspChain::capturePluginEntries() const
{
    std::vector<PluginEntry> out;
    const juce::ScopedLock sl (lock);
    for (auto& p : plugins)
    {
        PluginEntry e;
        e.format = p->getFormatName();
        e.path = p->getPath();
        e.bypassed = p->bypassed.load();
        e.displayName = p->getName();
        if (auto* jw = dynamic_cast<JucePluginWrapper*> (p.get()))
            e.identifier = jw->getIdentifier();
        if (auto* wa = dynamic_cast<WinampDspPlugin*> (p.get()))
            e.moduleIndex = wa->getModuleIndex();
        e.stateBase64 = p->getState().toBase64Encoding();
        out.push_back (e);
    }
    return out;
}

juce::StringArray DspChain::restorePlugins (const std::vector<PluginEntry>& entries)
{
    juce::StringArray errors;
    clearPlugins();
    for (auto& e : entries)
    {
        juce::String err;
        if (auto p = createPlugin (e, err))
        {
            Log::info ("DSP", "Plugin cargado: " + p->getName() + " (" + p->getFormatName() + ")");
            addPlugin (std::move (p));
        }
        else
        {
            Log::error ("DSP", err);
            errors.add (err);
        }
    }
    return errors;
}
} // namespace rosa
