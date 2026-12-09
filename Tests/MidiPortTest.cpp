/*
    MidiPortTest - prüft den MIDI-Ausgang der App so, wie FL Studio ihn sieht:

      1. Eigener Port "Critter Band" über Windows MIDI Services anlegen (MidiSender, Ziel "virtual")
      2. Der Port erscheint als WinMM-MIDI-Eingang (FL Studio, Ableton, Reaper ... lesen WinMM)
      3. Melodie (Kanal 1), Akkord (Kanal 2), Drums (Kanal 10) und Pitch-Bend kommen dort unverändert an
      4. Zeit vom Senden bis zum Empfang
      5. Port schließen -> Eingang verschwindet

    Exit-Code != 0 bei einem Fehler. Ohne Windows MIDI Services (älteres Windows, Paket fehlt) meldet er das und
    endet mit 2.
*/

#include <juce_audio_devices/juce_audio_devices.h>
#include "../Source/App/MidiSender.h"
#include "../Source/App/VirtualMidiPort.h"

using namespace juce;

namespace
{
int failures = 0;

void check (bool ok, const String& what)
{
    std::printf ("  [%s] %s\n", ok ? " ok " : "FEHL", what.toRawUTF8());
    if (! ok) ++failures;
}

struct Receiver : MidiInputCallback
{
    void handleIncomingMidiMessage (MidiInput*, const MidiMessage& m) override
    {
        const ScopedLock sl (lock);
        messages.add (m);
        times.add (Time::getMillisecondCounterHiRes());
    }

    CriticalSection lock;
    Array<MidiMessage> messages;
    Array<double> times;
};

MidiDeviceInfo findInput (const String& part)
{
    for (const auto& d : MidiInput::getAvailableDevices())
        if (d.name.containsIgnoreCase (part))
            return d;
    return {};
}

bool waitFor (std::function<bool()> condition, int ms)
{
    const auto end = Time::getMillisecondCounter() + (uint32) ms;
    while (Time::getMillisecondCounter() < end)
    {
        if (condition())
            return true;
        Thread::sleep (20);
    }
    return condition();
}
}

int main()
{
    ScopedJuceInitialiser_GUI init;
    std::printf ("Hummingbird MidiPortTest\n");

    if (! hb::VirtualMidiPort::isCompiledIn())
    {
        std::printf ("  ohne Windows MIDI Services gebaut (third_party/get-midi2.ps1)\n");
        return 2;
    }

    std::printf ("  WinMM-Eingaenge vorher:");
    for (const auto& d : MidiInput::getAvailableDevices())
        std::printf (" [%s]", d.name.toRawUTF8());
    std::printf ("\n");

    if (SystemStats::getEnvironmentVariable ("HB_MIDI_TRACE", {}).isNotEmpty())
        std::printf ("  Endpunkte (Windows MIDI Services):\n%s", hb::VirtualMidiPort::describeEndpoints().c_str());

    auto sender = std::make_unique<hb::MidiSender>();
    sender->setTarget (hb::MidiSender::virtualTarget);

    const bool opened = waitFor ([&] { const auto s = sender->getStatus().state; return s == hb::MidiSender::State::open || s == hb::MidiSender::State::failed; }, 30000);
    const auto status = sender->getStatus();
    check (opened && status.state == hb::MidiSender::State::open, "eigener Port angelegt " + status.error);
    if (status.state != hb::MidiSender::State::open)
    {
        std::printf ("\nFEHLGESCHLAGEN (%d Fehler)\n", failures);
        return status.error.contains ("25H2") || status.error.contains ("missing") ? 2 : 1;
    }

    if (const int hold = SystemStats::getEnvironmentVariable ("HB_MIDI_HOLD", "0").getIntValue(); hold > 0)
    {
        std::printf ("  Port bleibt %d s offen\n", hold);
        Thread::sleep (hold * 1000);
    }

    MidiDeviceInfo info;
    const bool visible = waitFor ([&] { info = findInput ("Critter Band"); return info.identifier.isNotEmpty(); }, 8000);

    std::printf ("  WinMM-Eingaenge nachher:");
    for (const auto& d : MidiInput::getAvailableDevices())
        std::printf (" [%s]", d.name.toRawUTF8());
    std::printf ("\n");
    if (SystemStats::getEnvironmentVariable ("HB_MIDI_TRACE", {}).isNotEmpty())
        std::printf ("  Endpunkte mit offenem Port:\n%s", hb::VirtualMidiPort::describeEndpoints().c_str());

    check (visible, "als MIDI-Eingang sichtbar (wie in FL Studio): \"" + info.name + "\"");

    if (visible)
    {
        Receiver receiver;
        auto input = MidiInput::openDevice (info.identifier, &receiver);
        check (input != nullptr, "Eingang geöffnet");

        if (input != nullptr)
        {
            input->start();
            Thread::sleep (300);

            MidiBuffer block;
            block.addEvent (MidiMessage::noteOn (1, 64, (uint8) 100), 0);       // Melodie
            block.addEvent (MidiMessage::noteOn (2, 52, (uint8) 85), 0);        // Akkord
            block.addEvent (MidiMessage::noteOn (2, 55, (uint8) 85), 0);
            block.addEvent (MidiMessage::noteOn (2, 59, (uint8) 85), 0);
            block.addEvent (MidiMessage::pitchWheel (1, 9000), 0);
            block.addEvent (MidiMessage::noteOn (10, 36, (uint8) 120), 0);      // Kick
            block.addEvent (MidiMessage::noteOff (1, 64), 0);
            block.addEvent (MidiMessage::noteOff (10, 36), 0);

            const double t0 = Time::getMillisecondCounterHiRes();
            sender->sendBlock (block);

            waitFor ([&] { const ScopedLock sl (receiver.lock); return receiver.messages.size() >= 8; }, 3000);
            input->stop();

            const ScopedLock sl (receiver.lock);
            check (receiver.messages.size() == 8, "alle 8 Nachrichten angekommen (" + String (receiver.messages.size()) + ")");

            bool sameOrder = receiver.messages.size() == 8;
            int i = 0;
            for (const auto meta : block)
            {
                if (i >= receiver.messages.size()) break;
                const auto& got = receiver.messages.getReference (i++);
                const auto want = meta.getMessage();
                if (got.getRawDataSize() != want.getRawDataSize() || std::memcmp (got.getRawData(), want.getRawData(), (size_t) want.getRawDataSize()) != 0)
                {
                    std::printf ("    erwartet %s, bekommen %s\n", want.getDescription().toRawUTF8(), got.getDescription().toRawUTF8());
                    sameOrder = false;
                }
            }
            check (sameOrder, "Melodie (Kanal 1), Akkord (Kanal 2), Pitch-Bend und Kick (Kanal 10) unverändert");

            if (! receiver.times.isEmpty())
            {
                const double ms = receiver.times.getFirst() - t0;
                check (ms < 20.0, "Zeit bis zum Empfang " + String (ms, 2) + " ms");
            }
        }
    }

    sender.reset();
    const bool gone = waitFor ([] { return findInput ("Critter Band").identifier.isEmpty(); }, 8000);
    check (gone, "nach dem Schließen ist der Port wieder weg");

    std::printf ("\n%s (%d Fehler)\n", failures == 0 ? "ALLES OK" : "FEHLGESCHLAGEN", failures);
    return failures == 0 ? 0 : 1;
}
