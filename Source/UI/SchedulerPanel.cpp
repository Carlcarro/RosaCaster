#include "Panels.h"
#include <map>

namespace rosa
{
namespace
{
    const char* dayNames[] = { "Dom", "Lun", "Mar", "Mie", "Jue", "Vie", "Sab" };

    juce::String hhmm (int minutes)
    {
        return juce::String::formatted ("%02d:%02d", (minutes / 60) % 24, minutes % 60);
    }

    int parseHHMM (const juce::String& s, int fallback)
    {
        auto t = s.trim();
        if (! t.containsChar (':')) return fallback;
        const int h = t.upToFirstOccurrenceOf (":", false, false).getIntValue();
        const int m = t.fromFirstOccurrenceOf (":", false, false).getIntValue();
        if (h < 0 || h > 23 || m < 0 || m > 59) return fallback;
        return h * 60 + m;
    }

    bool isActiveNow (const ScheduleEntry& e, const juce::Time& now)
    {
        if (! e.enabled) return false;
        const int minutes = now.getHours() * 60 + now.getMinutes();
        const int day = now.getDayOfWeek();             // 0 = domingo
        const int prevDay = (day + 6) % 7;
        if (e.startMinutes <= e.stopMinutes)
            return (e.daysMask & (1 << day)) && minutes >= e.startMinutes && minutes < e.stopMinutes;
        // Cruza la medianoche (ej. 22:00 a 02:00)
        return ((e.daysMask & (1 << day)) && minutes >= e.startMinutes)
            || ((e.daysMask & (1 << prevDay)) && minutes < e.stopMinutes);
    }
}

void SchedulerPanel::tick (AppController& app)
{
    static std::map<size_t, bool> previous;
    if (! app.config.schedulerEnabled)
    {
        previous.clear();
        return;
    }

    const auto now = juce::Time::getCurrentTime();
    for (size_t i = 0; i < app.config.schedule.size(); ++i)
    {
        const auto& e = app.config.schedule[i];
        const bool active = isActiveNow (e, now);
        auto it = previous.find (i);
        const bool changed = it == previous.end() ? active : it->second != active;
        previous[i] = active;
        if (! changed) continue;

        const auto range = hhmm (e.startMinutes) + " - " + hhmm (e.stopMinutes);
        if (active)
        {
            Log::info ("Programador", "Inicio programado (" + range + ")");
            app.engine.startStreaming (e.encoderId);
        }
        else
        {
            Log::info ("Programador", "Fin programado (" + range + ")");
            app.engine.stopStreaming (e.encoderId);
        }
    }
}

SchedulerPanel::SchedulerPanel (AppController& a) : app (a)
{
    enableToggle.setToggleState (app.config.schedulerEnabled, juce::dontSendNotification);
    enableToggle.onClick = [this] { app.config.schedulerEnabled = enableToggle.getToggleState(); commit(); };
    addAndMakeVisible (enableToggle);

    list.setRowHeight (28);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colour (0x99101010));
    addAndMakeVisible (list);

    for (int d = 0; d < 7; ++d)
    {
        auto* t = dayToggles.add (new juce::ToggleButton (dayNames[d]));
        daysRow.addAndMakeVisible (t);
    }

    form.addRow ("", itemEnabled);
    form.addRow ("Dias", daysRow);
    form.addRow ("Hora de inicio (HH:MM)", startTime);
    form.addRow ("Hora de fin (HH:MM)", stopTime);
    form.addRow ("Encoder", encoderBox);
    form.addRow ("", saveButton);
    addAndMakeVisible (form);

    addAndMakeVisible (addButton);
    addAndMakeVisible (removeButton);

    addButton.onClick = [this]
    {
        app.config.schedule.push_back ({});
        commit();
        list.selectRow ((int) app.config.schedule.size() - 1);
    };
    removeButton.onClick = [this]
    {
        auto r = list.getSelectedRow();
        if (juce::isPositiveAndBelow (r, (int) app.config.schedule.size()))
        {
            app.config.schedule.erase (app.config.schedule.begin() + r);
            commit();
        }
    };
    saveButton.setColour (juce::TextButton::buttonColourId, Colours::darkGreen);
    saveButton.onClick = [this] { storeSelected(); commit(); };

    info.setText ("Inicia y detiene la transmision automaticamente. Si la hora de fin es menor que la de inicio, "
                  "el bloque cruza la medianoche. Fuera de los bloques puedes iniciar o detener a mano.",
                  juce::dontSendNotification);
    info.setColour (juce::Label::textColourId, Colours::dimText);
    addAndMakeVisible (info);

    loadSelected();
}

void SchedulerPanel::commit()
{
    app.save();
    list.updateContent();
    list.repaint();
}

int SchedulerPanel::getNumRows() { return (int) app.config.schedule.size(); }

void SchedulerPanel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (! juce::isPositiveAndBelow (row, (int) app.config.schedule.size())) return;
    const auto& e = app.config.schedule[(size_t) row];
    if (selected) g.fillAll (Colours::green.withAlpha (0.25f));

    juce::StringArray days;
    for (int d = 0; d < 7; ++d)
        if (e.daysMask & (1 << d)) days.add (dayNames[d]);

    juce::String enc = "Todos";
    for (auto& c : app.config.encoders)
        if (c.id == e.encoderId) enc = c.name;

    g.setColour (e.enabled ? Colours::text : Colours::dimText);
    g.setFont (juce::FontOptions (14.0f));
    g.drawText (hhmm (e.startMinutes) + " - " + hhmm (e.stopMinutes) + "    " + days.joinIntoString (" ") + "    [" + enc + "]",
                8, 0, w - 16, h, juce::Justification::centredLeft, true);
}

void SchedulerPanel::selectedRowsChanged (int) { loadSelected(); }

void SchedulerPanel::loadSelected()
{
    encoderBox.clear (juce::dontSendNotification);
    encoderBox.addItem ("Todos los encoders habilitados", 1);
    for (size_t i = 0; i < app.config.encoders.size(); ++i)
        encoderBox.addItem (app.config.encoders[i].name, (int) i + 2);

    const auto r = list.getSelectedRow();
    const bool has = juce::isPositiveAndBelow (r, (int) app.config.schedule.size());
    form.setEnabled (has);
    if (! has) return;

    const auto& e = app.config.schedule[(size_t) r];
    itemEnabled.setToggleState (e.enabled, juce::dontSendNotification);
    for (int d = 0; d < 7; ++d)
        dayToggles[d]->setToggleState ((e.daysMask & (1 << d)) != 0, juce::dontSendNotification);
    startTime.setText (hhmm (e.startMinutes));
    stopTime.setText (hhmm (e.stopMinutes));
    encoderBox.setSelectedId (1, juce::dontSendNotification);
    for (size_t i = 0; i < app.config.encoders.size(); ++i)
        if (app.config.encoders[i].id == e.encoderId)
            encoderBox.setSelectedId ((int) i + 2, juce::dontSendNotification);
}

void SchedulerPanel::storeSelected()
{
    const auto r = list.getSelectedRow();
    if (! juce::isPositiveAndBelow (r, (int) app.config.schedule.size())) return;
    auto& e = app.config.schedule[(size_t) r];
    e.enabled = itemEnabled.getToggleState();
    e.daysMask = 0;
    for (int d = 0; d < 7; ++d)
        if (dayToggles[d]->getToggleState()) e.daysMask |= (1 << d);
    e.startMinutes = parseHHMM (startTime.getText(), e.startMinutes);
    e.stopMinutes = parseHHMM (stopTime.getText(), e.stopMinutes);
    const int idx = encoderBox.getSelectedId() - 2;
    e.encoderId = juce::isPositiveAndBelow (idx, (int) app.config.encoders.size()) ? app.config.encoders[(size_t) idx].id : juce::String();
}

void SchedulerPanel::resized()
{
    auto r = getLocalBounds().reduced (16);
    enableToggle.setBounds (r.removeFromTop (28));
    info.setBounds (r.removeFromBottom (40));
    r.removeFromTop (8);
    auto left = r.removeFromLeft (r.getWidth() / 2);
    auto buttons = left.removeFromBottom (32);
    addButton.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (6);
    removeButton.setBounds (buttons.removeFromLeft (110));
    left.removeFromBottom (6);
    list.setBounds (left);
    r.removeFromLeft (12);
    form.setBounds (r);
    auto dr = daysRow.getLocalBounds();
    const int w = dr.getWidth() / 7;
    for (auto* t : dayToggles)
        t->setBounds (dr.removeFromLeft (w));
}
} // namespace rosa
