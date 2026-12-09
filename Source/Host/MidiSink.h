#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace hb
{
/** Ziel für die erzeugten Noten außerhalb des Prozessors (MIDI-Ausgang der App). Wird vom Audio-Thread aufgerufen:
    sendBlock darf nicht blockieren und keinen Speicher anfordern. */
struct MidiSink
{
    virtual ~MidiSink() = default;
    virtual void sendBlock (const juce::MidiBuffer&) noexcept = 0;
};
}
