#include "Config.h"

namespace rosa
{
using juce::String;
using juce::XmlElement;

juce::String makeUniqueId()
{
    return juce::Uuid().toDashedString().substring (0, 8);
}

String serverTypeName (ServerType t)
{
    switch (t)
    {
        case ServerType::Icecast2:    return "Icecast 2";
        case ServerType::ShoutcastV1: return "Shoutcast v1";
        case ServerType::ShoutcastV2: return "Shoutcast v2";
    }
    return {};
}

String codecName (Codec c)
{
    switch (c)
    {
        case Codec::MP3:       return "MP3";
        case Codec::AAC:       return "AAC-LC";
        case Codec::HEAAC:     return "AAC+ (HE-AAC)";
        case Codec::OggVorbis: return "Ogg Vorbis";
        case Codec::Opus:      return "Opus";
        case Codec::FLAC:      return "FLAC (Ogg)";
        case Codec::Custom:    return "Personalizado";
    }
    return {};
}

//==============================================================================
std::unique_ptr<XmlElement> StationInfo::toXml (const String& tag) const
{
    auto x = std::make_unique<XmlElement> (tag);
    x->setAttribute ("name", name);
    x->setAttribute ("genre", genre);
    x->setAttribute ("url", url);
    x->setAttribute ("description", description);
    x->setAttribute ("public", isPublic);
    return x;
}

void StationInfo::fromXml (const XmlElement* x)
{
    if (x == nullptr) return;
    name        = x->getStringAttribute ("name", name);
    genre       = x->getStringAttribute ("genre", genre);
    url         = x->getStringAttribute ("url", url);
    description = x->getStringAttribute ("description", description);
    isPublic    = x->getBoolAttribute ("public", isPublic);
}

//==============================================================================
std::unique_ptr<XmlElement> EncoderConfig::toXml() const
{
    auto x = std::make_unique<XmlElement> ("ENCODER");
    x->setAttribute ("id", id);
    x->setAttribute ("name", name);
    x->setAttribute ("enabled", enabled);
    x->setAttribute ("codec", (int) codec);
    x->setAttribute ("bitrate", bitrateKbps);
    x->setAttribute ("sampleRate", sampleRate);
    x->setAttribute ("channels", channels);
    x->setAttribute ("customCommand", customCommand);
    x->setAttribute ("customContentType", customContentType);
    x->setAttribute ("server", (int) server);
    x->setAttribute ("host", host);
    x->setAttribute ("port", port);
    x->setAttribute ("mount", mount);
    x->setAttribute ("user", user);
    // La contrasena se guarda ofuscada (no es cifrado fuerte, solo evita lectura casual).
    x->setAttribute ("pass", juce::Base64::toBase64 (password));
    x->setAttribute ("sid", streamId);
    x->setAttribute ("sendMetadata", sendMetadata);
    x->setAttribute ("metaCharset", (int) metadataCharset);
    x->setAttribute ("reconnect", reconnectDelaySeconds);
    x->setAttribute ("overrideStation", overrideStation);
    x->addChildElement (station.toXml ("STATION").release());
    return x;
}

void EncoderConfig::fromXml (const XmlElement& x)
{
    id                = x.getStringAttribute ("id", makeUniqueId());
    name              = x.getStringAttribute ("name", name);
    enabled           = x.getBoolAttribute ("enabled", enabled);
    codec             = (Codec) juce::jlimit (0, (int) Codec::Custom, x.getIntAttribute ("codec", (int) codec));
    bitrateKbps       = x.getIntAttribute ("bitrate", bitrateKbps);
    sampleRate        = x.getIntAttribute ("sampleRate", sampleRate);
    channels          = juce::jlimit (1, 2, x.getIntAttribute ("channels", channels));
    customCommand     = x.getStringAttribute ("customCommand", customCommand);
    customContentType = x.getStringAttribute ("customContentType", customContentType);
    server            = (ServerType) juce::jlimit (0, 2, x.getIntAttribute ("server", (int) server));
    host              = x.getStringAttribute ("host", host);
    port              = x.getIntAttribute ("port", port);
    mount             = x.getStringAttribute ("mount", mount);
    user              = x.getStringAttribute ("user", user);
    {
        juce::MemoryOutputStream mo;
        if (juce::Base64::convertFromBase64 (mo, x.getStringAttribute ("pass")))
            password = mo.toUTF8();
    }
    streamId              = x.getIntAttribute ("sid", streamId);
    sendMetadata          = x.getBoolAttribute ("sendMetadata", sendMetadata);
    metadataCharset       = (MetadataCharset) juce::jlimit (0, 2, x.getIntAttribute ("metaCharset", 0));
    reconnectDelaySeconds = juce::jmax (1, x.getIntAttribute ("reconnect", reconnectDelaySeconds));
    overrideStation       = x.getBoolAttribute ("overrideStation", overrideStation);
    station.fromXml (x.getChildByName ("STATION"));
}

String EncoderConfig::describeTarget() const
{
    String s = serverTypeName (server) + "  " + host + ":" + String (port);
    if (server == ServerType::Icecast2)    s << mount;
    if (server == ServerType::ShoutcastV2) s << "  SID " << streamId;
    return s;
}

//==============================================================================
std::unique_ptr<XmlElement> SourceConfig::toXml() const
{
    auto x = std::make_unique<XmlElement> ("SOURCE");
    x->setAttribute ("type", (int) type);
    x->setAttribute ("loopbackDevice", loopbackDeviceId);
    x->setAttribute ("networkUrl", networkUrl);
    x->setAttribute ("networkSampleRate", networkSampleRate);
    x->setAttribute ("monitor", monitorDeviceName);
    if (deviceStateXml.isNotEmpty())
        if (auto dev = juce::parseXML (deviceStateXml))
            x->addChildElement (dev.release());
    return x;
}

void SourceConfig::fromXml (const XmlElement* x)
{
    if (x == nullptr) return;
    type              = (Type) juce::jlimit (0, 3, x->getIntAttribute ("type", (int) type));
    loopbackDeviceId  = x->getStringAttribute ("loopbackDevice");
    networkUrl        = x->getStringAttribute ("networkUrl");
    networkSampleRate = x->getIntAttribute ("networkSampleRate", 44100);
    monitorDeviceName = x->getStringAttribute ("monitor");
    if (auto* dev = x->getChildByName ("DEVICESETUP"))
        deviceStateXml = dev->toString (XmlElement::TextFormat().singleLine().withoutHeader());
}

//==============================================================================
std::unique_ptr<XmlElement> DspConfig::toXml() const
{
    auto x = std::make_unique<XmlElement> ("DSP");
    x->setAttribute ("inGain", inputGainDb);
    x->setAttribute ("outGain", outputGainDb);
    x->setAttribute ("eq", eqEnabled);
    for (size_t i = 0; i < eqBands.size(); ++i)
    {
        auto* b = x->createNewChildElement ("BAND");
        b->setAttribute ("index", (int) i);
        b->setAttribute ("kind", (int) eqBands[i].kind);
        b->setAttribute ("freq", eqBands[i].frequency);
        b->setAttribute ("gain", eqBands[i].gainDb);
        b->setAttribute ("q", eqBands[i].q);
    }
    x->setAttribute ("comp", compEnabled);
    x->setAttribute ("compThr", compThresholdDb);
    x->setAttribute ("compRatio", compRatio);
    x->setAttribute ("compAtk", compAttackMs);
    x->setAttribute ("compRel", compReleaseMs);
    x->setAttribute ("compMakeup", compMakeupDb);
    x->setAttribute ("lim", limiterEnabled);
    x->setAttribute ("limCeil", limiterCeilingDb);
    x->setAttribute ("limRel", limiterReleaseMs);
    x->setAttribute ("pluginsFirst", pluginsFirst);

    for (auto& p : plugins)
    {
        auto* e = x->createNewChildElement ("PLUGIN");
        e->setAttribute ("format", p.format);
        e->setAttribute ("path", p.path);
        e->setAttribute ("identifier", p.identifier);
        e->setAttribute ("module", p.moduleIndex);
        e->setAttribute ("bypass", p.bypassed);
        e->setAttribute ("name", p.displayName);
        e->addTextElement (p.stateBase64);
    }
    return x;
}

void DspConfig::fromXml (const XmlElement* x)
{
    if (x == nullptr) return;
    inputGainDb  = (float) x->getDoubleAttribute ("inGain", inputGainDb);
    outputGainDb = (float) x->getDoubleAttribute ("outGain", outputGainDb);
    eqEnabled    = x->getBoolAttribute ("eq", eqEnabled);
    for (auto* b : x->getChildWithTagNameIterator ("BAND"))
    {
        auto i = b->getIntAttribute ("index", -1);
        if (i >= 0 && i < (int) eqBands.size())
        {
            auto& band = eqBands[(size_t) i];
            band.kind      = (EqBand::Kind) juce::jlimit (0, 2, b->getIntAttribute ("kind", (int) band.kind));
            band.frequency = (float) b->getDoubleAttribute ("freq", band.frequency);
            band.gainDb    = (float) b->getDoubleAttribute ("gain", band.gainDb);
            band.q         = (float) b->getDoubleAttribute ("q", band.q);
        }
    }
    compEnabled      = x->getBoolAttribute ("comp", compEnabled);
    compThresholdDb  = (float) x->getDoubleAttribute ("compThr", compThresholdDb);
    compRatio        = (float) x->getDoubleAttribute ("compRatio", compRatio);
    compAttackMs     = (float) x->getDoubleAttribute ("compAtk", compAttackMs);
    compReleaseMs    = (float) x->getDoubleAttribute ("compRel", compReleaseMs);
    compMakeupDb     = (float) x->getDoubleAttribute ("compMakeup", compMakeupDb);
    limiterEnabled   = x->getBoolAttribute ("lim", limiterEnabled);
    limiterCeilingDb = (float) x->getDoubleAttribute ("limCeil", limiterCeilingDb);
    limiterReleaseMs = (float) x->getDoubleAttribute ("limRel", limiterReleaseMs);
    pluginsFirst     = x->getBoolAttribute ("pluginsFirst", pluginsFirst);

    plugins.clear();
    for (auto* e : x->getChildWithTagNameIterator ("PLUGIN"))
    {
        PluginEntry p;
        p.format      = e->getStringAttribute ("format");
        p.path        = e->getStringAttribute ("path");
        p.identifier  = e->getStringAttribute ("identifier");
        p.moduleIndex = e->getIntAttribute ("module");
        p.bypassed    = e->getBoolAttribute ("bypass");
        p.displayName = e->getStringAttribute ("name");
        p.stateBase64 = e->getAllSubText().trim();
        plugins.push_back (p);
    }
}

//==============================================================================
std::unique_ptr<XmlElement> MetadataConfig::toXml() const
{
    auto x = std::make_unique<XmlElement> ("METADATA");
    x->setAttribute ("mode", (int) mode);
    x->setAttribute ("manual", manualText);
    x->setAttribute ("file", filePath);
    x->setAttribute ("firstLine", firstLineOnly);
    x->setAttribute ("xmlElement", xmlElement);
    x->setAttribute ("template", templateText);
    x->setAttribute ("url", url);
    x->setAttribute ("poll", pollMs);
    x->setAttribute ("prefix", prefix);
    x->setAttribute ("suffix", suffix);
    x->setAttribute ("ignore", ignoreIfContains);
    x->setAttribute ("whenEmpty", textWhenEmpty);
    return x;
}

void MetadataConfig::fromXml (const XmlElement* x)
{
    if (x == nullptr) return;
    mode             = (Mode) juce::jlimit (0, 4, x->getIntAttribute ("mode", (int) mode));
    manualText       = x->getStringAttribute ("manual");
    filePath         = x->getStringAttribute ("file");
    firstLineOnly    = x->getBoolAttribute ("firstLine", true);
    xmlElement       = x->getStringAttribute ("xmlElement", xmlElement);
    templateText     = x->getStringAttribute ("template", templateText);
    url              = x->getStringAttribute ("url");
    pollMs           = juce::jlimit (250, 60000, x->getIntAttribute ("poll", pollMs));
    prefix           = x->getStringAttribute ("prefix");
    suffix           = x->getStringAttribute ("suffix");
    ignoreIfContains = x->getStringAttribute ("ignore");
    textWhenEmpty    = x->getStringAttribute ("whenEmpty");
}

//==============================================================================
std::unique_ptr<XmlElement> AppConfig::toXml() const
{
    auto x = std::make_unique<XmlElement> ("ROSACASTER");
    x->setAttribute ("version", 1);
    x->addChildElement (station.toXml ("STATION").release());
    x->addChildElement (source.toXml().release());
    x->addChildElement (dsp.toXml().release());
    x->addChildElement (metadata.toXml().release());

    auto* encs = x->createNewChildElement ("ENCODERS");
    for (auto& e : encoders)
        encs->addChildElement (e.toXml().release());

    auto* sch = x->createNewChildElement ("SCHEDULER");
    sch->setAttribute ("enabled", schedulerEnabled);
    for (auto& s : schedule)
    {
        auto* e = sch->createNewChildElement ("ITEM");
        e->setAttribute ("enabled", s.enabled);
        e->setAttribute ("days", s.daysMask);
        e->setAttribute ("start", s.startMinutes);
        e->setAttribute ("stop", s.stopMinutes);
        e->setAttribute ("encoder", s.encoderId);
    }

    auto* o = x->createNewChildElement ("OPTIONS");
    o->setAttribute ("startWithWindows", options.startWithWindows);
    o->setAttribute ("autoStream", options.startStreamingOnLaunch);
    o->setAttribute ("restartOnCrash", options.restartOnCrash);
    o->setAttribute ("preventSleep", options.preventSleep);
    o->setAttribute ("askOnClose", options.askOnClose);
    o->setAttribute ("tray", options.minimizeToTray);
    o->setAttribute ("instanceName", options.instanceName);
    o->setAttribute ("ffmpeg", options.ffmpegPath);
    return x;
}

void AppConfig::fromXml (const XmlElement& x)
{
    station.fromXml (x.getChildByName ("STATION"));
    source.fromXml (x.getChildByName ("SOURCE"));
    dsp.fromXml (x.getChildByName ("DSP"));
    metadata.fromXml (x.getChildByName ("METADATA"));

    encoders.clear();
    if (auto* encs = x.getChildByName ("ENCODERS"))
        for (auto* e : encs->getChildWithTagNameIterator ("ENCODER"))
        {
            EncoderConfig c;
            c.fromXml (*e);
            encoders.push_back (c);
        }

    schedule.clear();
    if (auto* sch = x.getChildByName ("SCHEDULER"))
    {
        schedulerEnabled = sch->getBoolAttribute ("enabled");
        for (auto* e : sch->getChildWithTagNameIterator ("ITEM"))
        {
            ScheduleEntry s;
            s.enabled      = e->getBoolAttribute ("enabled", true);
            s.daysMask     = e->getIntAttribute ("days", 0x7f);
            s.startMinutes = e->getIntAttribute ("start");
            s.stopMinutes  = e->getIntAttribute ("stop");
            s.encoderId    = e->getStringAttribute ("encoder");
            schedule.push_back (s);
        }
    }

    if (auto* o = x.getChildByName ("OPTIONS"))
    {
        options.startWithWindows       = o->getBoolAttribute ("startWithWindows");
        options.startStreamingOnLaunch = o->getBoolAttribute ("autoStream");
        options.restartOnCrash         = o->getBoolAttribute ("restartOnCrash", true);
        options.preventSleep           = o->getBoolAttribute ("preventSleep", true);
        options.askOnClose             = o->getBoolAttribute ("askOnClose", true);
        options.minimizeToTray         = o->getBoolAttribute ("tray");
        options.instanceName           = o->getStringAttribute ("instanceName", options.instanceName);
        options.ffmpegPath             = o->getStringAttribute ("ffmpeg");
    }
}

bool AppConfig::load (const juce::File& f)
{
    if (! f.existsAsFile())
        return false;
    auto xml = juce::parseXML (f);
    if (xml == nullptr || ! xml->hasTagName ("ROSACASTER"))
        return false;
    fromXml (*xml);
    return true;
}

bool AppConfig::save (const juce::File& f) const
{
    f.getParentDirectory().createDirectory();
    // Escritura atomica: primero a un temporal y luego se reemplaza.
    juce::TemporaryFile tmp (f);
    if (! toXml()->writeTo (tmp.getFile()))
        return false;
    return tmp.overwriteTargetFileWithTemporary();
}

juce::File AppConfig::getInstanceDirectory (const String& instanceName)
{
    auto safe = juce::File::createLegalFileName (instanceName.isEmpty() ? String ("Principal") : instanceName);
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("RosaCaster").getChildFile (safe);
}
} // namespace rosa
