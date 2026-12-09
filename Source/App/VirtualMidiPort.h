#pragma once

/*
    Eigener MIDI-Ausgang "Critter Band" über Windows MIDI Services (App-to-App Virtual Device).

    Windows 11 25H2 bringt den MIDI-Dienst (midisrv) und den Baustein für virtuelle Geräte mit. Die Schnittstelle
    Windows.Devices.Midi2 liegt (bis sie in Windows enthalten ist) als Windows.Devices.Midi2.dll neben der exe
    (NuGet-Paket Windows.Devices.Midi2, MIT, third_party/get-midi2.ps1). C++/WinRT findet sie dort von selbst.

    Andere Programme (FL Studio über WinMM) sehen danach einen MIDI-Eingang mit dem Gerätenamen.
    Alle Aufrufe auf demselben Thread (MTA), siehe MidiSender.

    Ohne Midi2-Paket beim Bauen (HB_WITH_MIDI2 = 0) meldet open() immer "nicht verfügbar".
*/

#include <memory>
#include <string>
#include <cstdint>

namespace hb
{
class VirtualMidiPort
{
public:
    VirtualMidiPort();
    ~VirtualMidiPort();

    /** Gerät anlegen und öffnen. error = Grund auf Englisch (für Protokoll/Tooltip). */
    bool open (const std::wstring& name, std::string& error);
    void close();
    bool isOpen() const noexcept;

    /** Eine MIDI-1.0-Kanalnachricht (Status + 1 oder 2 Datenbytes). */
    bool send (uint8_t status, uint8_t data1, uint8_t data2);

    /** Mit Windows MIDI Services gebaut? */
    static bool isCompiledIn() noexcept;

    /** Alle MIDI-Endpunkte von Windows MIDI Services als Text (Fehlersuche). */
    static std::string describeEndpoints();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
