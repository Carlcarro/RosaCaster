#include "Vst2Host.h"
#include "PluginWindow.h"
#include "Core/Log.h"

namespace rosa
{
namespace
{
    thread_local Vst2Plugin* pluginBeingLoaded = nullptr;

    vst2::EntryProc findEntry (juce::DynamicLibrary& lib)
    {
        if (auto f = lib.getFunction ("VSTPluginMain")) return reinterpret_cast<vst2::EntryProc> (f);
        if (auto f = lib.getFunction ("main"))          return reinterpret_cast<vst2::EntryProc> (f);
        if (auto f = lib.getFunction ("main_plugin"))   return reinterpret_cast<vst2::EntryProc> (f);
        return nullptr;
    }
}

//==============================================================================
/** Componente que aloja la ventana nativa del editor VST2. */
class Vst2Plugin::EditorComponent final : public juce::Component, private juce::Timer
{
public:
    explicit EditorComponent (Vst2Plugin& p) : owner (p)
    {
        int w = 400, h = 300;
        vst2::Rect* r = nullptr;
        owner.dispatch (vst2::opEditGetRect, 0, 0, &r);
        if (r != nullptr && r->right > r->left && r->bottom > r->top)
        {
            w = r->right - r->left;
            h = r->bottom - r->top;
        }
        setSize (w, h);
        setOpaque (true);
    }

    ~EditorComponent() override { closeNative(); }

    void paint (juce::Graphics& g) override { g.fillAll (juce::Colours::black); }

    void openNativeIfNeeded()
    {
        if (isOpen) return;
        if (auto* peer = getPeer())
        {
            owner.dispatch (vst2::opEditOpen, 0, 0, peer->getNativeHandle());
            isOpen = true;
            // Algunos plugins informan el tamano real solo despues de abrir el editor
            vst2::Rect* r = nullptr;
            owner.dispatch (vst2::opEditGetRect, 0, 0, &r);
            if (r != nullptr && r->right > r->left && r->bottom > r->top)
                setSize (r->right - r->left, r->bottom - r->top);
            startTimer (30);
        }
    }

    void closeNative()
    {
        stopTimer();
        if (isOpen)
        {
            owner.dispatch (vst2::opEditClose);
            isOpen = false;
        }
    }

private:
    void timerCallback() override { owner.dispatch (vst2::opEditIdle); }

    Vst2Plugin& owner;
    bool isOpen = false;
};

//==============================================================================
bool Vst2Plugin::looksLikeVst2 (const juce::File& dll)
{
    juce::DynamicLibrary lib;
    if (! lib.open (dll.getFullPathName()))
        return false;
    const bool ok = findEntry (lib) != nullptr;
    lib.close();
    return ok;
}

std::unique_ptr<Vst2Plugin> Vst2Plugin::load (const juce::File& dll, juce::String& error)
{
    std::unique_ptr<Vst2Plugin> p (new Vst2Plugin());
    p->path = dll;

    if (! p->library.open (dll.getFullPathName()))
    {
       #if JUCE_64BIT
        error = "No se pudo cargar " + dll.getFileName() + ". Si el plugin es de 32 bits, usa RosaCaster de 32 bits.";
       #else
        error = "No se pudo cargar " + dll.getFileName() + ". Si el plugin es de 64 bits, usa RosaCaster de 64 bits.";
       #endif
        return nullptr;
    }

    auto entry = findEntry (p->library);
    if (entry == nullptr)
    {
        error = dll.getFileName() + " no es un plugin VST2";
        return nullptr;
    }

    pluginBeingLoaded = p.get();
    vst2::Effect* eff = nullptr;
    try { eff = entry (&Vst2Plugin::hostCallback); }
    catch (...) { eff = nullptr; }
    pluginBeingLoaded = nullptr;

    if (eff == nullptr || eff->magic != vst2::kMagic)
    {
        error = dll.getFileName() + ": el plugin no se inicializo correctamente";
        return nullptr;
    }

    p->effect = eff;
    eff->hostReserved1 = reinterpret_cast<intptr_t> (p.get());

    p->dispatch (vst2::opOpen);

    if (p->dispatch (vst2::opGetPlugCategory) == vst2::categoryShell)
    {
        error = dll.getFileName() + " es un contenedor (shell) de varios plugins; no esta soportado.";
        p->dispatch (vst2::opClose);
        p->effect = nullptr;
        return nullptr;
    }

    if ((eff->flags & vst2::flagCanReplacing) == 0 || eff->processReplacing == nullptr)
    {
        error = dll.getFileName() + " no soporta procesamiento 'replacing' (plugin demasiado antiguo)";
        p->dispatch (vst2::opClose);
        p->effect = nullptr;
        return nullptr;
    }

    char buf[256] = {};
    p->dispatch (vst2::opGetEffectName, 0, 0, buf);
    p->name = juce::String::fromUTF8 (buf).trim();
    if (p->name.isEmpty())
    {
        std::memset (buf, 0, sizeof (buf));
        p->dispatch (vst2::opGetProductString, 0, 0, buf);
        p->name = juce::String::fromUTF8 (buf).trim();
    }
    if (p->name.isEmpty())
        p->name = dll.getFileNameWithoutExtension();

    return p;
}

Vst2Plugin::~Vst2Plugin()
{
    closeEditor();
    window.reset();
    if (effect != nullptr)
    {
        release();
        dispatch (vst2::opClose);
        effect = nullptr;
    }
    library.close();
}

intptr_t Vst2Plugin::dispatch (int32_t opcode, int32_t index, intptr_t value, void* ptr, float opt)
{
    if (effect == nullptr || effect->dispatcher == nullptr)
        return 0;
    return effect->dispatcher (effect, opcode, index, value, ptr, opt);
}

void Vst2Plugin::prepare (double sr, int bs)
{
    if (effect == nullptr) return;
    if (active) release();

    sampleRate = sr;
    blockSize = bs;
    dispatch (vst2::opSetSampleRate, 0, 0, nullptr, (float) sr);
    dispatch (vst2::opSetBlockSize, 0, bs);
    dispatch (vst2::opMainsChanged, 0, 1);
    dispatch (vst2::opStartProcess);
    active = true;

    const int nIn = juce::jmax (2, (int) effect->numInputs);
    const int nOut = juce::jmax (2, (int) effect->numOutputs);
    inBuf.setSize (nIn, bs);
    outBuf.setSize (nOut, bs);
    inPtrs.allocate ((size_t) nIn, true);
    outPtrs.allocate ((size_t) nOut, true);

    std::memset (&timeInfo, 0, sizeof (timeInfo));
    timeInfo.sampleRate = sr;
    timeInfo.tempo = 120.0;
    timeInfo.timeSigNumerator = 4;
    timeInfo.timeSigDenominator = 4;
    timeInfo.flags = vst2::timeTransportPlaying | vst2::timeTempoValid | vst2::timeSigValid;
}

void Vst2Plugin::release()
{
    if (effect != nullptr && active)
    {
        dispatch (vst2::opStopProcess);
        dispatch (vst2::opMainsChanged, 0, 0);
        active = false;
    }
}

void Vst2Plugin::process (juce::AudioBuffer<float>& buffer)
{
    if (effect == nullptr || ! active)
        return;

    const int n = buffer.getNumSamples();
    if (n > inBuf.getNumSamples())
        return; // no deberia pasar: el motor nunca excede el tamano preparado

    const int nIn = inBuf.getNumChannels();
    const int nOut = outBuf.getNumChannels();

    for (int c = 0; c < nIn; ++c)
    {
        if (c < buffer.getNumChannels())
            inBuf.copyFrom (c, 0, buffer, c, 0, n);
        else
            inBuf.clear (c, 0, n);
        inPtrs[c] = inBuf.getWritePointer (c);
    }
    for (int c = 0; c < nOut; ++c)
    {
        outBuf.clear (c, 0, n);
        outPtrs[c] = outBuf.getWritePointer (c);
    }

    effect->processReplacing (effect, inPtrs.get(), outPtrs.get(), n);
    timeInfo.samplePos += n;

    if (effect->numOutputs == 1)
    {
        buffer.copyFrom (0, 0, outBuf, 0, 0, n);
        if (buffer.getNumChannels() > 1)
            buffer.copyFrom (1, 0, outBuf, 0, 0, n);
    }
    else
    {
        for (int c = 0; c < juce::jmin (buffer.getNumChannels(), nOut); ++c)
            buffer.copyFrom (c, 0, outBuf, c, 0, n);
    }
}

bool Vst2Plugin::hasEditor() const
{
   #if JUCE_WINDOWS
    return effect != nullptr && (effect->flags & vst2::flagHasEditor) != 0;
   #else
    return false;
   #endif
}

void Vst2Plugin::showEditor()
{
    if (! hasEditor())
        return;

    if (window == nullptr)
    {
        editorComponent = new EditorComponent (*this);
        window = std::make_unique<PluginWindow> (name + "  [VST2]", editorComponent, false);
        window->onClose = [this] { closeEditor(); };
    }

    window->setVisible (true);
    window->toFront (true);
    editorComponent->openNativeIfNeeded();
}

void Vst2Plugin::closeEditor()
{
    if (editorComponent != nullptr)
        editorComponent->closeNative();
    if (window != nullptr)
    {
        // El editor nativo se recrea al volver a abrir
        window.reset();
        editorComponent = nullptr;
    }
}

void Vst2Plugin::onEditorResize (int w, int h)
{
    if (editorComponent != nullptr)
        editorComponent->setSize (w, h);
}

juce::MemoryBlock Vst2Plugin::getState()
{
    juce::MemoryOutputStream out;
    out.writeString ("RCV2");
    if (effect == nullptr)
        return out.getMemoryBlock();

    out.writeInt ((int) dispatch (vst2::opGetProgram));

    if ((effect->flags & vst2::flagProgramChunks) != 0)
    {
        void* data = nullptr;
        const auto size = dispatch (vst2::opGetChunk, 0, 0, &data);
        out.writeBool (true);
        out.writeInt64 ((juce::int64) (data != nullptr ? size : 0));
        if (data != nullptr && size > 0)
            out.write (data, (size_t) size);
    }
    else
    {
        out.writeBool (false);
        out.writeInt (effect->numParams);
        for (int i = 0; i < effect->numParams; ++i)
            out.writeFloat (effect->getParameter (effect, i));
    }
    return out.getMemoryBlock();
}

void Vst2Plugin::setState (const juce::MemoryBlock& mb)
{
    if (effect == nullptr || mb.isEmpty())
        return;
    juce::MemoryInputStream in (mb, false);
    if (in.readString() != "RCV2")
        return;

    const int program = in.readInt();
    if (program >= 0 && program < effect->numPrograms)
        dispatch (vst2::opSetProgram, 0, program);

    if (in.readBool())
    {
        const auto size = in.readInt64();
        if (size > 0 && size < (1ll << 31))
        {
            juce::MemoryBlock chunk ((size_t) size);
            in.read (chunk.getData(), (int) size);
            dispatch (vst2::opSetChunk, 0, (intptr_t) size, chunk.getData());
        }
    }
    else
    {
        const int n = in.readInt();
        for (int i = 0; i < n && i < effect->numParams; ++i)
            effect->setParameter (effect, i, in.readFloat());
    }
}

//==============================================================================
intptr_t ROSA_VSTCALL Vst2Plugin::hostCallback (vst2::Effect* eff, int32_t opcode, int32_t index, intptr_t value, void* ptr, float opt)
{
    Vst2Plugin* self = nullptr;
    if (eff != nullptr && eff->hostReserved1 != 0)
        self = reinterpret_cast<Vst2Plugin*> (eff->hostReserved1);
    else
        self = pluginBeingLoaded;

    if (opcode == vst2::hostVersion)
        return 2400;

    if (self == nullptr)
        return 0;

    return self->handleHostCallback (opcode, index, value, ptr, opt);
}

intptr_t Vst2Plugin::handleHostCallback (int32_t opcode, int32_t index, intptr_t value, void* ptr, float)
{
    switch (opcode)
    {
        case vst2::hostCurrentId:        return effect != nullptr ? effect->uniqueID : 0;
        case vst2::hostIdle:             return 1;
        case vst2::hostGetTime:          return reinterpret_cast<intptr_t> (&timeInfo);
        case vst2::hostGetSampleRate:    return (intptr_t) sampleRate;
        case vst2::hostGetBlockSize:     return blockSize;
        case vst2::hostGetCurrentProcessLevel: return juce::MessageManager::existsAndIsCurrentThread() ? 1 : 2;
        case vst2::hostGetAutomationState: return 1;
        case vst2::hostGetLanguage:      return 3; // espanol
        case vst2::hostIOChanged:        return 1;
        case vst2::hostUpdateDisplay:    return 1;
        case vst2::hostBeginEdit:
        case vst2::hostEndEdit:
        case vst2::hostAutomate:         return 1;

        case vst2::hostSizeWindow:
        {
            // index = ancho, value = alto
            const int w = (int) index, h = (int) value;
            if (juce::MessageManager::existsAndIsCurrentThread())
                onEditorResize (w, h);
            else
                juce::MessageManager::callAsync ([this, w, h] { onEditorResize (w, h); });
            return 1;
        }

        case vst2::hostGetVendorString:
            if (ptr != nullptr) std::strcpy (static_cast<char*> (ptr), "Rosa.FM");
            return 1;
        case vst2::hostGetProductString:
            if (ptr != nullptr) std::strcpy (static_cast<char*> (ptr), "RosaCaster");
            return 1;
        case vst2::hostGetVendorVersion:
            return 100;

        case vst2::hostGetDirectory:
            return 0;

        case vst2::hostCanDo:
        {
            if (ptr == nullptr) return 0;
            const juce::String what (static_cast<const char*> (ptr));
            if (what == "sendVstTimeInfo" || what == "sizeWindow" || what == "supplyIdle"
                || what == "startStopProcess")
                return 1;
            return -1;
        }

        default:
            return 0;
    }
}
} // namespace rosa
