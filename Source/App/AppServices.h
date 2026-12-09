#pragma once

/* Was die App der Oberfläche zur Verfügung stellt (Audio-Geräte, MIDI-Ausgang, Einstellungen).
   In Tests und im Editor-Bild gibt es keine App: get() liefert dann nullptr und die Oberfläche blendet diese Teile aus. */

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_data_structures/juce_data_structures.h>

namespace hb
{
class MidiSender;

struct AppServices
{
    juce::AudioDeviceManager& deviceManager;
    MidiSender& midiSender;
    juce::PropertiesFile& settings;

    /** Neues MIDI-Ziel wählen und merken. */
    std::function<void (const juce::String& target)> setMidiTarget;

    static AppServices* get() noexcept               { return instance(); }
    static void set (AppServices* s) noexcept         { instance() = s; }

private:
    static AppServices*& instance() noexcept         { static AppServices* p = nullptr; return p; }
};
}
