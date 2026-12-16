#include "Panels.h"

namespace rosa
{
namespace
{
    enum Columns { colOn = 1, colName, colTarget, colFormat, colState, colKbps, colListeners, colTime };

    //==========================================================================
    /** Ventana de edicion de un encoder. */
    class EncoderEditor : public juce::Component
    {
    public:
        EncoderEditor (const EncoderConfig& c, std::function<void (const EncoderConfig&)> onOk)
            : cfg (c), callback (std::move (onOk))
        {
            form.addHeading ("General");
            form.addRow ("Nombre", name);
            form.addRow ("", enabled);

            form.addHeading ("Codificacion");
            codec.addItemList ({ "MP3", "AAC-LC", "AAC+ (HE-AAC, requiere ffmpeg con libfdk_aac)", "Ogg Vorbis", "Opus", "FLAC (Ogg)", "Personalizado" }, 1);
            form.addRow ("Formato", codec);
            for (auto b : { 32, 48, 64, 96, 112, 128, 160, 192, 256, 320 })
                bitrate.addItem (juce::String (b) + " kbps", b);
            form.addRow ("Bitrate", bitrate);
            for (auto r : { 22050, 32000, 44100, 48000 })
                sampleRate.addItem (juce::String (r) + " Hz", r);
            form.addRow ("Frecuencia de salida", sampleRate);
            channels.addItem ("Estereo", 2);
            channels.addItem ("Mono", 1);
            form.addRow ("Canales", channels);
            customCommand.setMultiLine (false);
            customCommand.setTextToShowWhenEmpty ("{FFMPEG} -f s16le -ar {INRATE} -ac 2 -i pipe:0 -c:a libmp3lame -b:a {BR}k -f mp3 pipe:1", juce::Colours::grey);
            form.addRow ("Comando personalizado", customCommand);
            form.addRow ("Content-Type", contentType);

            form.addHeading ("Servidor");
            server.addItemList ({ "Icecast 2", "Shoutcast v1", "Shoutcast v2" }, 1);
            form.addRow ("Tipo de servidor", server);
            form.addRow ("Direccion (host o IP)", host);
            port.setInputRestrictions (5, "0123456789");
            form.addRow ("Puerto", port);
            form.addRow ("Punto de montaje", mount);
            form.addRow ("Usuario", user);
            password.setPasswordCharacter ((juce::juce_wchar) 0x2022);
            form.addRow ("Contrasena", password);
            sid.setInputRestrictions (3, "0123456789");
            form.addRow ("Stream ID (SID)", sid);
            form.addRow ("", sendMeta);
            charset.addItemList ({ "Automatico", "UTF-8", "Latin-1 (ISO-8859-1)" }, 1);
            form.addRow ("Codificacion del titulo", charset);
            reconnect.setInputRestrictions (3, "0123456789");
            form.addRow ("Reintentar cada (s)", reconnect);

            form.addHeading ("Datos de la emisora");
            form.addRow ("", overrideStation);
            form.addRow ("Nombre", stName);
            form.addRow ("Genero", stGenre);
            form.addRow ("Sitio web", stUrl);
            form.addRow ("Descripcion", stDesc);

            name.setText (c.name);
            enabled.setButtonText ("Habilitado (se inicia con 'Iniciar transmision')");
            enabled.setToggleState (c.enabled, juce::dontSendNotification);
            codec.setSelectedId ((int) c.codec + 1);
            bitrate.setSelectedId (c.bitrateKbps);
            if (bitrate.getSelectedId() == 0) { bitrate.addItem (juce::String (c.bitrateKbps) + " kbps", c.bitrateKbps); bitrate.setSelectedId (c.bitrateKbps); }
            sampleRate.setSelectedId (c.sampleRate);
            channels.setSelectedId (c.channels);
            customCommand.setText (c.customCommand);
            contentType.setText (c.customContentType);
            server.setSelectedId ((int) c.server + 1);
            host.setText (c.host);
            port.setText (juce::String (c.port));
            mount.setText (c.mount);
            user.setText (c.user);
            password.setText (c.password);
            sid.setText (juce::String (c.streamId));
            sendMeta.setButtonText ("Enviar titulo de la cancion (metadatos)");
            sendMeta.setToggleState (c.sendMetadata, juce::dontSendNotification);
            charset.setSelectedId ((int) c.metadataCharset + 1);
            reconnect.setText (juce::String (c.reconnectDelaySeconds));
            overrideStation.setButtonText ("Usar datos propios para este encoder (si no, los de Opciones)");
            overrideStation.setToggleState (c.overrideStation, juce::dontSendNotification);
            stName.setText (c.station.name);
            stGenre.setText (c.station.genre);
            stUrl.setText (c.station.url);
            stDesc.setText (c.station.description);

            codec.onChange = server.onChange = overrideStation.onClick = [this] { updateVisibility(); };

            viewport.setViewedComponent (&form, false);
            viewport.setScrollBarsShown (true, false);
            addAndMakeVisible (viewport);
            addAndMakeVisible (okButton);
            addAndMakeVisible (cancelButton);
            okButton.setColour (juce::TextButton::buttonColourId, Colours::darkGreen);
            okButton.onClick = [this] { accept(); };
            cancelButton.onClick = [this] { close(); };

            updateVisibility();
            setSize (640, 620);
        }

        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff141414)); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (10);
            auto buttons = r.removeFromBottom (36);
            cancelButton.setBounds (buttons.removeFromRight (120));
            buttons.removeFromRight (10);
            okButton.setBounds (buttons.removeFromRight (120));
            r.removeFromBottom (8);
            viewport.setBounds (r);
            form.setSize (r.getWidth() - viewport.getScrollBarThickness(), form.getIdealHeight());
        }

    private:
        void updateVisibility()
        {
            const bool custom = codec.getSelectedId() == (int) Codec::Custom + 1;
            const bool lossless = codec.getSelectedId() == (int) Codec::FLAC + 1;
            form.setRowVisible (customCommand, custom);
            form.setRowVisible (contentType, custom);
            form.setRowVisible (bitrate, ! lossless);
            const auto type = (ServerType) (server.getSelectedId() - 1);
            form.setRowVisible (mount, type == ServerType::Icecast2);
            form.setRowVisible (user, type == ServerType::Icecast2);
            form.setRowVisible (sid, type == ServerType::ShoutcastV2);
            const bool ov = overrideStation.getToggleState();
            for (auto* c : { &stName, &stGenre, &stUrl, &stDesc })
                form.setRowVisible (*c, ov);
            resized();
        }

        void accept()
        {
            EncoderConfig c = cfg;
            c.name = name.getText().trim();
            if (c.name.isEmpty()) c.name = "Encoder";
            c.enabled = enabled.getToggleState();
            c.codec = (Codec) (codec.getSelectedId() - 1);
            c.bitrateKbps = juce::jmax (8, bitrate.getSelectedId());
            c.sampleRate = juce::jmax (8000, sampleRate.getSelectedId());
            c.channels = juce::jlimit (1, 2, channels.getSelectedId());
            c.customCommand = customCommand.getText().trim();
            c.customContentType = contentType.getText().trim();
            c.server = (ServerType) (server.getSelectedId() - 1);
            c.host = host.getText().trim();
            c.port = juce::jlimit (1, 65535, port.getText().getIntValue());
            c.mount = mount.getText().trim();
            c.user = user.getText().trim();
            c.password = password.getText();
            c.streamId = juce::jmax (1, sid.getText().getIntValue());
            c.sendMetadata = sendMeta.getToggleState();
            c.metadataCharset = (MetadataCharset) (charset.getSelectedId() - 1);
            c.reconnectDelaySeconds = juce::jlimit (1, 600, reconnect.getText().getIntValue());
            c.overrideStation = overrideStation.getToggleState();
            c.station.name = stName.getText();
            c.station.genre = stGenre.getText();
            c.station.url = stUrl.getText();
            c.station.description = stDesc.getText();

            if (c.host.isEmpty())
            {
                showMessage ("Falta la direccion", "Escribe la direccion del servidor de streaming.", true);
                return;
            }
            if (c.codec == Codec::Custom && c.customCommand.isEmpty())
            {
                showMessage ("Falta el comando", "Escribe el comando del codificador personalizado.", true);
                return;
            }
            callback (c);
            close();
        }

        void close()
        {
            if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                dw->exitModalState (0);
        }

        EncoderConfig cfg;
        std::function<void (const EncoderConfig&)> callback;
        Form form { 180 };
        juce::Viewport viewport;
        juce::TextEditor name, customCommand, contentType, host, port, mount, user, password, sid, reconnect,
                         stName, stGenre, stUrl, stDesc;
        juce::ToggleButton enabled, sendMeta, overrideStation;
        juce::ComboBox codec, bitrate, sampleRate, channels, server, charset;
        juce::TextButton okButton { "Aceptar" }, cancelButton { "Cancelar" };
    };
}

//==============================================================================
EncodersPanel::EncodersPanel (AppController& a) : app (a)
{
    auto& h = table.getHeader();
    h.addColumn ("Activo", colOn, 60, 50, 70);
    h.addColumn ("Nombre", colName, 160);
    h.addColumn ("Destino", colTarget, 230);
    h.addColumn ("Formato", colFormat, 120);
    h.addColumn ("Estado", colState, 250);
    h.addColumn ("kbps", colKbps, 60);
    h.addColumn ("Oyentes", colListeners, 90);
    h.addColumn ("Al aire", colTime, 80);
    table.setModel (this);
    table.setRowHeight (30);
    table.setColour (juce::ListBox::backgroundColourId, juce::Colour (0x99101010));
    addAndMakeVisible (table);

    for (auto* b : { &addButton, &editButton, &dupButton, &removeButton, &startButton, &stopButton })
        addAndMakeVisible (b);

    addButton.onClick = [this] { editEncoder (-1); };
    editButton.onClick = [this] { editEncoder (table.getSelectedRow()); };
    dupButton.onClick = [this] { duplicateSelected(); };
    removeButton.onClick = [this] { removeSelected(); };
    startButton.onClick = [this]
    {
        auto r = table.getSelectedRow();
        if (juce::isPositiveAndBelow (r, (int) app.config.encoders.size()))
            app.engine.startStreaming (app.config.encoders[(size_t) r].id);
    };
    stopButton.onClick = [this]
    {
        auto r = table.getSelectedRow();
        if (juce::isPositiveAndBelow (r, (int) app.config.encoders.size()))
            app.engine.stopStreaming (app.config.encoders[(size_t) r].id);
    };

    hint.setText ("Cada encoder es una salida independiente (formato + servidor). Doble clic para editar. "
                  "Todos reciben la misma senal procesada.", juce::dontSendNotification);
    hint.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (hint);

    startTimerHz (2);
}

void EncodersPanel::resized()
{
    auto r = getLocalBounds().reduced (12);
    hint.setBounds (r.removeFromTop (24));
    auto buttons = r.removeFromBottom (34);
    r.removeFromBottom (8);
    table.setBounds (r);
    for (auto* b : { &addButton, &editButton, &dupButton, &removeButton })
    {
        b->setBounds (buttons.removeFromLeft (100));
        buttons.removeFromLeft (6);
    }
    stopButton.setBounds (buttons.removeFromRight (170));
    buttons.removeFromRight (6);
    startButton.setBounds (buttons.removeFromRight (170));
}

int EncodersPanel::getNumRows() { return (int) app.config.encoders.size(); }

void EncodersPanel::paintRowBackground (juce::Graphics& g, int, int, int, bool selected)
{
    if (selected)
        g.fillAll (Colours::green.withAlpha (0.25f));
}

void EncodersPanel::paintCell (juce::Graphics& g, int row, int col, int w, int h, bool)
{
    if (! juce::isPositiveAndBelow (row, (int) app.config.encoders.size()))
        return;
    const auto& c = app.config.encoders[(size_t) row];

    const AudioEngine::EncoderView* v = nullptr;
    for (auto& x : views)
        if (x.config.id == c.id) v = &x;

    juce::String text;
    juce::Colour colour = Colours::text;

    switch (col)
    {
        case colOn:
        {
            auto box = juce::Rectangle<float> (0, 0, 18, 18).withCentre ({ w / 2.0f, h / 2.0f });
            g.setColour (juce::Colour (0xff3a3a3a));
            g.drawRoundedRectangle (box, 3.0f, 1.5f);
            if (c.enabled)
            {
                g.setColour (Colours::green);
                g.fillRoundedRectangle (box.reduced (4.0f), 2.0f);
            }
            return;
        }
        case colName:   text = c.name; break;
        case colTarget: text = c.describeTarget(); break;
        case colFormat: text = codecName (c.codec) + (c.codec == Codec::FLAC ? juce::String() : " " + juce::String (c.bitrateKbps) + "k"); break;
        case colState:
            if (v != nullptr)
            {
                text = v->status.message;
                switch (v->status.state)
                {
                    case EncoderInstance::State::OnAir:      colour = Colours::green; break;
                    case EncoderInstance::State::Connecting: colour = Colours::orange; break;
                    case EncoderInstance::State::Waiting:    colour = Colours::red; break;
                    case EncoderInstance::State::Stopped:    colour = Colours::dimText; text = "Detenido"; break;
                }
                if (v->status.droppedFrames > 0 && v->status.state == EncoderInstance::State::OnAir)
                    text << "  (descartado " << juce::String (v->status.droppedFrames / 44100.0, 1) << " s)";
            }
            break;
        case colKbps:
            if (v != nullptr && v->status.state == EncoderInstance::State::OnAir) text = juce::String (juce::roundToInt (v->status.kbps));
            break;
        case colListeners:
            if (v != nullptr && v->status.listeners >= 0)
                text = juce::String (v->status.listeners) + " (" + juce::String (v->status.peakListeners) + ")";
            break;
        case colTime:
            if (v != nullptr && v->status.state == EncoderInstance::State::OnAir)
                text = formatDuration (juce::Time::getCurrentTime() - v->status.onAirSince);
            break;
        default: break;
    }

    g.setColour (colour);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (text, 6, 0, w - 8, h, juce::Justification::centredLeft, true);
}

void EncodersPanel::cellClicked (int row, int col, const juce::MouseEvent&)
{
    if (col == colOn && juce::isPositiveAndBelow (row, (int) app.config.encoders.size()))
    {
        auto& c = app.config.encoders[(size_t) row];
        c.enabled = ! c.enabled;
        if (! c.enabled)
            app.engine.stopStreaming (c.id);
        commit();
    }
}

void EncodersPanel::cellDoubleClicked (int row, int col, const juce::MouseEvent&)
{
    if (col != colOn)
        editEncoder (row);
}

void EncodersPanel::timerCallback()
{
    views = app.engine.getEncoderViews();
    table.repaint();
}

void EncodersPanel::commit()
{
    app.applyEncoders();
    app.save();
    table.updateContent();
    table.repaint();
}

void EncodersPanel::editEncoder (int index)
{
    EncoderConfig c;
    const bool isNew = ! juce::isPositiveAndBelow (index, (int) app.config.encoders.size());
    if (isNew)
    {
        c.id = makeUniqueId();
        c.name = "Encoder " + juce::String (app.config.encoders.size() + 1);
    }
    else
        c = app.config.encoders[(size_t) index];

    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = isNew ? "Nuevo encoder" : "Editar encoder: " + c.name;
    o.content.setOwned (new EncoderEditor (c, [this, isNew, index] (const EncoderConfig& edited)
    {
        if (isNew) app.config.encoders.push_back (edited);
        else if (juce::isPositiveAndBelow (index, (int) app.config.encoders.size()))
            app.config.encoders[(size_t) index] = edited;
        commit();
    }));
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.escapeKeyTriggersCloseButton = true;
    o.launchAsync();
}

void EncodersPanel::removeSelected()
{
    const auto r = table.getSelectedRow();
    if (! juce::isPositiveAndBelow (r, (int) app.config.encoders.size()))
        return;
    const auto name = app.config.encoders[(size_t) r].name;
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Eliminar encoder",
                                        "Eliminar \"" + name + "\"?", "Eliminar", "Cancelar", this,
                                        juce::ModalCallbackFunction::create ([this, r] (int result)
    {
        if (result == 1 && juce::isPositiveAndBelow (r, (int) app.config.encoders.size()))
        {
            app.config.encoders.erase (app.config.encoders.begin() + r);
            commit();
        }
    }));
}

void EncodersPanel::duplicateSelected()
{
    const auto r = table.getSelectedRow();
    if (! juce::isPositiveAndBelow (r, (int) app.config.encoders.size()))
        return;
    auto c = app.config.encoders[(size_t) r];
    c.id = makeUniqueId();
    c.name << " (copia)";
    c.enabled = false;
    app.config.encoders.push_back (c);
    commit();
}
} // namespace rosa
