#pragma once

/*
    MIDI-Ausgang der App: der Audio-Thread legt die Noten in eine sperrfreie Warteschlange, ein eigener Thread
    schickt sie sofort weiter - an den eigenen Port "Critter Band" (Windows MIDI Services) oder an einen
    vorhandenen MIDI-Ausgang (WinMM, z.B. loopMIDI).

    Ziel-Kennung (gespeichert in den App-Einstellungen):
      "virtual"        eigener Port "Critter Band"
      "device:<id>"    vorhandener Ausgang (juce::MidiDeviceInfo::identifier)
      "none"           aus
*/

#include <juce_audio_devices/juce_audio_devices.h>
#include "../Host/MidiSink.h"

namespace hb
{
class MidiSender : public MidiSink,
                   private juce::Thread
{
public:
    static constexpr const char* virtualTarget = "virtual";
    static constexpr const char* noTarget = "none";
    static constexpr const wchar_t* portName = L"Critter Band";

    MidiSender();
    ~MidiSender() override;

    /** Ziel wählen (Message-Thread). Wird im Sende-Thread geöffnet; Ergebnis über getStatus(). */
    void setTarget (const juce::String& target);
    juce::String getTarget() const;

    enum class State { off, opening, open, failed, serviceHung };
    struct Status { State state = State::off; juce::String name, error; };

    /** Antwortet der Windows-MIDI-Dienst beim Öffnen des eigenen Ports länger als hungAfterMs nicht, meldet der Status
        serviceHung (bekannter Windows-Fehler: midisrv hängt nach dem Schließen eines virtuellen Geräts). */
    static constexpr int hungAfterMs = 8000;
    Status getStatus() const;

    /** Vom Audio-Thread. */
    void sendBlock (const juce::MidiBuffer&) noexcept override;

    /** Alle Noten auf allen Kanälen aus (Message-Thread, z.B. beim Beenden). */
    void sendAllNotesOff();

    /** Gesendete Nachrichten seit dem Start (Anzeige, Tests). */
    int getSentCount() const noexcept { return sent.load(); }

    std::function<void()> onStatusChanged;   // Message-Thread

private:
    void run() override;
    void openTarget (const juce::String& target);
    void closeCurrent();
    void setStatus (State, const juce::String& name, const juce::String& error);

    juce::AbstractFifo fifo { 8192 };
    std::vector<juce::uint32> queue;
    juce::WaitableEvent wake;

    mutable juce::CriticalSection lock;
    juce::String target { noTarget }, requested;
    bool targetChanged = false;
    Status status;
    std::atomic<int> sent { 0 }, dropped { 0 };
    std::atomic<bool> allOffRequested { false };
    std::atomic<juce::uint32> openingSince { 0 };

    struct Backend;
    std::unique_ptr<Backend> backend;   // nur im Sende-Thread
};
}
