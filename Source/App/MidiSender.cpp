#include "MidiSender.h"
#include "VirtualMidiPort.h"

namespace hb
{
struct MidiSender::Backend
{
    VirtualMidiPort port;
    std::unique_ptr<juce::MidiOutput> device;

    bool send (juce::uint32 packed)
    {
        const auto status = (juce::uint8) (packed >> 16), d1 = (juce::uint8) (packed >> 8), d2 = (juce::uint8) packed;
        if (port.isOpen())
            return port.send (status, d1, d2);
        if (device != nullptr)
        {
            const int size = juce::MidiMessage::getMessageLengthFromFirstByte (status);
            device->sendMessageNow (size == 2 ? juce::MidiMessage (status, d1) : juce::MidiMessage (status, d1, d2));
            return true;
        }
        return false;
    }
};

MidiSender::MidiSender() : juce::Thread ("Hummingbird MIDI")
{
    queue.resize ((size_t) fifo.getTotalSize());
    startThread (juce::Thread::Priority::highest);
}

MidiSender::~MidiSender()
{
    signalThreadShouldExit();
    wake.signal();
    stopThread (3000);
}

void MidiSender::setTarget (const juce::String& t)
{
    {
        const juce::ScopedLock sl (lock);
        requested = t.isEmpty() ? juce::String (noTarget) : t;
        target = requested;
        targetChanged = true;
    }
    wake.signal();
}

juce::String MidiSender::getTarget() const
{
    const juce::ScopedLock sl (lock);
    return target;
}

MidiSender::Status MidiSender::getStatus() const
{
    const juce::ScopedLock sl (lock);
    auto s = status;
    // der eigene Port hängt beim Öffnen: Windows-MIDI-Dienst antwortet nicht
    if (s.state == State::opening && target == virtualTarget
        && juce::Time::getMillisecondCounter() - openingSince.load() > (juce::uint32) hungAfterMs)
        s.state = State::serviceHung;
    return s;
}

void MidiSender::setStatus (State s, const juce::String& name, const juce::String& error)
{
    {
        const juce::ScopedLock sl (lock);
        status = { s, name, error };
    }
    if (onStatusChanged)
        juce::MessageManager::callAsync ([cb = onStatusChanged] { cb(); });
}

void MidiSender::sendBlock (const juce::MidiBuffer& midi) noexcept
{
    bool any = false;
    for (const auto meta : midi)
    {
        if (meta.numBytes < 1 || meta.numBytes > 3 || meta.data[0] < 0x80 || meta.data[0] >= 0xf0)
            continue;   // nur Kanalnachrichten

        const juce::uint32 packed = ((juce::uint32) meta.data[0] << 16)
                                  | ((juce::uint32) (meta.numBytes > 1 ? meta.data[1] : 0) << 8)
                                  | (juce::uint32) (meta.numBytes > 2 ? meta.data[2] : 0);
        const auto scope = fifo.write (1);
        if (scope.blockSize1 + scope.blockSize2 == 0)
        {
            ++dropped;
            continue;
        }
        queue[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = packed;
        any = true;
    }

    if (any)
        wake.signal();
}

void MidiSender::sendAllNotesOff()
{
    // nicht über die Warteschlange (die hat nur einen Schreiber: den Audio-Thread)
    allOffRequested = true;
    wake.signal();
}

void MidiSender::closeCurrent()
{
    if (backend != nullptr)
    {
        backend->port.close();
        backend->device.reset();
    }
}

void MidiSender::openTarget (const juce::String& t)
{
    closeCurrent();

    if (t == noTarget)
    {
        setStatus (State::off, {}, {});
        return;
    }

    openingSince = juce::Time::getMillisecondCounter();
    setStatus (State::opening, {}, {});

    if (t == virtualTarget)
    {
        // Name änderbar für Tests (HB_MIDI_PORT_NAME), sonst "Hummingbird"
        const auto name = juce::SystemStats::getEnvironmentVariable ("HB_MIDI_PORT_NAME", juce::String (portName));
       #if JUCE_LINUX || JUCE_MAC
        // ALSA bzw. CoreMIDI legen eigene Ports direkt an
        backend->device = juce::MidiOutput::createNewDevice (name);
        if (backend->device != nullptr)
            setStatus (State::open, name, {});
        else
            setStatus (State::failed, name, "the MIDI port could not be created (is the ALSA sequencer available?)");
        return;
       #endif
        std::string error;
        if (backend->port.open (name.toWideCharPointer(), error))
            setStatus (State::open, name, {});
        else
            setStatus (State::failed, name, juce::String (error));
        return;
    }

    const auto id = t.fromFirstOccurrenceOf ("device:", false, false);
    juce::String name;
    for (const auto& d : juce::MidiOutput::getAvailableDevices())
        if (d.identifier == id)
            name = d.name;

    backend->device = juce::MidiOutput::openDevice (id);
    if (backend->device != nullptr)
        setStatus (State::open, name.isNotEmpty() ? name : backend->device->getName(), {});
    else
        setStatus (State::failed, name, "the MIDI output could not be opened (in use or unplugged?)");
}

void MidiSender::run()
{
    backend = std::make_unique<Backend>();

    while (! threadShouldExit())
    {
        wake.wait (50);

        juce::String newTarget;
        bool change = false;
        {
            const juce::ScopedLock sl (lock);
            if (targetChanged)
            {
                newTarget = requested;
                targetChanged = false;
                change = true;
            }
        }
        if (change)
            openTarget (newTarget);

        if (allOffRequested.exchange (false))
            for (juce::uint32 ch = 0; ch < 16; ++ch)
            {
                backend->send (((0xb0u | ch) << 16) | (123u << 8));   // All Notes Off
                backend->send (((0xb0u | ch) << 16) | (64u << 8));    // Haltepedal aus
                backend->send (((0xe0u | ch) << 16) | (64u));         // Pitch-Bend Mitte
            }

        const int ready = fifo.getNumReady();
        if (ready > 0)
        {
            const auto scope = fifo.read (ready);
            const auto sendRange = [this] (int start, int count)
            {
                for (int i = 0; i < count; ++i)
                    if (backend->send (queue[(size_t) (start + i)]))
                        ++sent;
            };
            sendRange (scope.startIndex1, scope.blockSize1);
            sendRange (scope.startIndex2, scope.blockSize2);
        }
    }

    closeCurrent();
    backend.reset();
}
}
