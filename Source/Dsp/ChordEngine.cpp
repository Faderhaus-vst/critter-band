#include "ChordEngine.h"
#include "../Model/Scales.h"
#include "Harmony.h"
#include <algorithm>

namespace hb
{
namespace chords
{
const char* const* typeNames()
{
    static const char* names[] = { "choice.chord.diatonicTriad", "choice.chord.diatonicSeventh", "choice.chord.major",
                                   "choice.chord.minor", "choice.chord.dominant7", "choice.chord.major7", "choice.chord.minor7",
                                   "choice.chord.sus2", "choice.chord.sus4", "choice.chord.power" };
    return names;
}

const char* const* voicingNames()
{
    static const char* names[] = { "choice.voicing.melodyOnTop", "choice.voicing.close", "choice.voicing.open" };
    return names;
}

const char* const* qualitySuffixes()
{
    // Reihenfolge = gespeicherter Index (Akkordspur), nur hinten anhängen
    static const char* names[] = { "", "m", "dim", "aug", "7", "maj7", "m7", "m7b5", "dim7", "sus2", "sus4", "5",
                                   "6", "m6", "add9", "madd9", "9", "maj9", "m9", "11", "m11", "13", "7#9", "7sus4", "7b9",
                                   "7#5", "mMaj7" };
    static_assert (sizeof (names) / sizeof (names[0]) == numQualities, "numQualities anpassen");
    return names;
}

namespace
{
    struct Intervals { std::array<int, 4> steps {}; int count = 0; };


    int pitchClass (int n) { return ((n % 12) + 12) % 12; }
}

int pitchClass_ (int n) { return ((n % 12) + 12) % 12; }

namespace
{

    Intervals fixed (int type)
    {
        switch (type)
        {
            case major:     return { { 0, 4, 7 }, 3 };
            case minor:     return { { 0, 3, 7 }, 3 };
            case dominant7: return { { 0, 4, 7, 10 }, 4 };
            case major7:    return { { 0, 4, 7, 11 }, 4 };
            case minor7:    return { { 0, 3, 7, 10 }, 4 };
            case sus2:      return { { 0, 2, 7 }, 3 };
            case sus4:      return { { 0, 5, 7 }, 3 };
            case power:     return { { 0, 7 }, 2 };
            default:        return { { 0, 4, 7 }, 3 };
        }
    }

    int qualityOf (const Intervals& iv, int type)
    {
        if (type == power) return 11;
        if (type == sus2)  return 9;
        if (type == sus4)  return 10;

        const bool minor3 = iv.steps[1] == 3;
        const int fifth = iv.steps[2];
        if (iv.count == 3)
        {
            if (fifth == 6) return 2;                   // dim
            if (fifth == 8) return 3;                   // aug
            return minor3 ? 1 : 0;
        }

        const int seventh = iv.steps[3];
        if (fifth == 6) return seventh == 9 ? 8 : 7;     // dim7 / m7b5
        if (minor3)     return 6;                        // m7
        return seventh == 11 ? 5 : 4;                    // maj7 / 7
    }
}

Chord build (int sung, const Settings& s)
{
    Chord c;
    if (sung < 0 || sung > 127)
        return c;

    Intervals iv;
    int root = sung;
    int diatonicType = -1;

    if (s.type == diatonicTriad || s.type == diatonicSeventh)
    {
        // Critter Band (HANDOFF §7.3/7.4): Stufe der gesungenen Note (außerhalb der Tonart die nächsttiefere),
        // Stufenakkord der (Akkord-)Tonleiter als Drei- bzw. Vierklang
        const auto [rootPc, t] = harmony::chordForMelody (sung, s.root, s.scale, s.type == diatonicSeventh);
        root = sung - pitchClass (sung - rootPc);
        const auto& ti = harmony::type (t);
        iv.count = juce::jmin (4, ti.count);
        for (int k = 0; k < iv.count; ++k)
            iv.steps[(size_t) k] = ti.iv[(size_t) k];
        diatonicType = t;
    }
    else
    {
        iv = fixed (s.type);
    }

    c.root = root;
    c.quality = diatonicType >= 0 ? diatonicType : qualityOf (iv, s.type);

    int notes[8];
    int count = 0;
    const auto add = [&] (int n) { if (count < 8) notes[count++] = n; };

    switch (s.voicing)
    {
        case melodyOnTop:
            if (diatonicType >= 0)
            {
                // Grundton, Terz, (Septime,) Quinte unter der Melodie, ohne deren Tonklasse; Anzahl inkl. Melodie
                int under[4] = {};
                const int n = harmony::voiceUnder (pitchClass (root), diatonicType, sung, iv.count == 4 ? 4 : 3, under);
                for (int i = 0; i < n; ++i)
                    add (under[i]);
                break;
            }
            // jeden Akkordton direkt unter den gesungenen Ton legen; der Ton selbst ist die Oberstimme
            for (int k = 0; k < iv.count; ++k)
            {
                const int pc = pitchClass (root + iv.steps[(size_t) k]);
                int n = sung - 1;
                while (pitchClass (n) != pc) --n;
                if (pitchClass (sung) != pc)
                    add (n);
            }
            if (s.type == power)
                add (root - 12);   // Power: Grundton zusätzlich tiefer für Fülle
            break;

        case open:
            add (root - 12);
            for (int k = 1; k < iv.count; ++k)
            {
                const int step = iv.steps[(size_t) k];
                if (step == 7) add (root - 12 + 7);          // Quinte unten
                else           add (root + step);            // Terz, Septime, sus eine Oktave höher
            }
            if (s.type == power)
                add (root);
            break;

        case close:
        default:
            for (int k = 0; k < iv.count; ++k)
                add (root - 12 + iv.steps[(size_t) k]);
            break;
    }

    for (int i = 0; i < count; ++i)
        notes[i] += 12 * s.octave;

    if (s.bass)
    {
        int lowest = 128;
        for (int i = 0; i < count; ++i) lowest = std::min (lowest, notes[i]);
        int b = root - 24 + 12 * s.octave;
        while (b >= lowest) b -= 12;
        add (b);
    }

    std::sort (notes, notes + count);
    for (int i = 0; i < count && c.count < (int) c.notes.size(); ++i)
    {
        const int n = notes[i];
        if (n < 0 || n > 127) continue;
        if (c.count > 0 && c.notes[(size_t) c.count - 1] == n) continue;
        c.notes[(size_t) c.count++] = n;
    }
    return c;
}

juce::Array<int> intervalsOf (int quality)
{
    switch (quality)
    {
        case 1:  return { 0, 3, 7 };
        case 2:  return { 0, 3, 6 };
        case 3:  return { 0, 4, 8 };
        case 4:  return { 0, 4, 7, 10 };
        case 5:  return { 0, 4, 7, 11 };
        case 6:  return { 0, 3, 7, 10 };
        case 7:  return { 0, 3, 6, 10 };
        case 8:  return { 0, 3, 6, 9 };
        case 9:  return { 0, 2, 7 };
        case 10: return { 0, 5, 7 };
        case 11: return { 0, 7 };
        case 12: return { 0, 4, 7, 9 };
        case 13: return { 0, 3, 7, 9 };
        case 14: return { 0, 4, 7, 14 };
        case 15: return { 0, 3, 7, 14 };
        case 16: return { 0, 4, 7, 10, 14 };
        case 17: return { 0, 4, 7, 11, 14 };
        case 18: return { 0, 3, 7, 10, 14 };
        case 19: return { 0, 4, 7, 10, 14, 17 };
        case 20: return { 0, 3, 7, 10, 14, 17 };
        case 21: return { 0, 4, 7, 10, 14, 21 };
        case 22: return { 0, 4, 7, 10, 15 };
        case 23: return { 0, 5, 7, 10 };
        case 24: return { 0, 4, 7, 10, 13 };
        case 25: return { 0, 4, 8, 10 };
        case 26: return { 0, 3, 7, 11 };
        default: return { 0, 4, 7 };
    }
}

std::pair<int, int> diatonicChord (int pitchClass, int keyRoot, int scale, bool seventh)
{
    Settings s;
    s.type = seventh ? diatonicSeventh : diatonicTriad;
    s.voicing = close;
    s.root = keyRoot;
    s.scale = scale;
    const auto c = build (60 + (((pitchClass % 12) + 12) % 12), s);
    return { pitchClass_ (c.root), c.quality };
}

juce::String name (const Chord& c, bool german)
{
    if (c.root < 0)
        return {};
    const auto* roots = german ? scales::rootNamesGerman() : scales::rootNames();
    return juce::String (roots[pitchClass (c.root)]) + qualitySuffixes()[c.quality];
}
}

//==============================================================================
void ChordEngine::setSettings (const ChordEngineSettings& s) noexcept
{
    settings = s;
    settings.melodyChannel = juce::jlimit (1, 16, settings.melodyChannel);
    settings.chordChannel = juce::jlimit (1, 16, settings.chordChannel);
}

void ChordEngine::startChord (int note, int velocity, juce::MidiBuffer& out, int pos)
{
    if (paletteActive >= 0)
        return;   // ein Akkord aus der Palette ist gewählt und überschreibt die Melodie-Akkorde
    stopChord (out, pos);
    if (! settings.chords)
        return;

    chordNote = note;
    const auto chord = chords::build (note, settings.chord);
    const int vel = juce::jlimit (1, 127, juce::roundToInt ((float) velocity * settings.chordVelocity));
    soundingChannel = settings.chordChannel;
    for (int i = 0; i < chord.count; ++i)
    {
        const int n = chord.notes[(size_t) i];
        if (melodyNote == n && melodyNoteChannel == soundingChannel)
            continue;   // die Melodie (schon klingend, Gleiten) spielt diesen Ton bereits auf demselben Kanal
        out.addEvent (juce::MidiMessage::noteOn (soundingChannel, n, (juce::uint8) vel), pos);
        sounding[(size_t) soundingCount++] = n;
    }

    // ohne Melodie fehlt bei "Melodie oben" sonst der gesungene Ton
    if (! settings.melody && settings.chord.voicing == chords::melodyOnTop && soundingCount < (int) sounding.size())
    {
        out.addEvent (juce::MidiMessage::noteOn (soundingChannel, note, (juce::uint8) vel), pos);
        sounding[(size_t) soundingCount++] = note;
    }

    displayQuality = chord.quality;
    displayRoot = chord.root;
    publishDisplay (note);
}

void ChordEngine::publishDisplay (int melody) noexcept
{
    int count = 0;
    for (int i = 0; i < soundingCount && count < (int) displayNotes.size(); ++i)
        displayNotes[(size_t) count++] = sounding[(size_t) i];
    bool melodyInChord = false;
    for (int i = 0; i < count; ++i)
        melodyInChord = melodyInChord || displayNotes[(size_t) i].load() == melody;
    if (melody >= 0 && ! melodyInChord && count < (int) displayNotes.size())
        displayNotes[(size_t) count++] = melody;
    displayCount = count;
}

void ChordEngine::setPaletteChord (int rootPc, int type) noexcept
{
    paletteRequest = rootPc < 0 ? -1 : (rootPc % 12) * 32 + juce::jlimit (0, 31, type);
}

void ChordEngine::processPalette (juce::MidiBuffer& out, int velocity)
{
    const int request = paletteRequest.load();
    if (request == paletteActive)
        return;

    // Wechsel: alten Akkord beenden, neuen spielen (Palette überschreibt die Melodie-Akkorde)
    stopChord (out, 0);
    paletteActive = request;
    if (request < 0)
        return;

    const int rootPc = request / 32, type = request % 32;
    int notes[4] = {};
    const int n = harmony::voiceFree (rootPc, type, notes);
    soundingChannel = settings.chordChannel;
    for (int i = 0; i < n && soundingCount < (int) sounding.size(); ++i)
    {
        const int note = juce::jlimit (0, 127, notes[i] + 12 * settings.chord.octave);
        out.addEvent (juce::MidiMessage::noteOn (soundingChannel, note, (juce::uint8) juce::jlimit (1, 127, velocity)), 0);
        sounding[(size_t) soundingCount++] = note;
    }
    displayRoot = 60 + rootPc;
    displayQuality = type;
    publishDisplay (-1);
}

void ChordEngine::stopChord (juce::MidiBuffer& out, int pos)
{
    for (int i = 0; i < soundingCount; ++i)
        out.addEvent (juce::MidiMessage::noteOff (soundingChannel, sounding[(size_t) i]), pos);
    soundingCount = 0;
    chordNote = -1;
    displayRoot = -1;
    displayCount = 0;
}

void ChordEngine::process (const juce::MidiBuffer& in, juce::MidiBuffer& out)
{
    for (const auto meta : in)
    {
        const auto m = meta.getMessage();
        const int pos = meta.samplePosition;

        if (m.isNoteOn() && settings.slideHoldSamples > 0 && currentSung >= 0 && paletteActive < 0
            && (soundingCount > 0 || melodyNote >= 0) && settings.melodyWaits)
        {
            // Gleiten, Hummingbird: Melodie (und ggf. Akkord) bleiben, bis die Stimme auf dem neuen Ton landet
            currentSung = m.getNoteNumber();
            if (currentSung == (melodyNote >= 0 ? melodyNote : chordNote))
                pendingNote = -1;
            else
            {
                pendingNote = currentSung;
                pendingVelocity = m.getVelocity();
                pendingAt = clock + pos;
            }
        }
        else if (m.isNoteOn() && settings.slideHoldSamples > 0 && currentSung >= 0 && soundingCount > 0 && paletteActive < 0)
        {
            // Gleiten (neuer Ton, bevor der alte losgelassen ist): die Melodie folgt sofort, der Akkord wartet, ob
            // die Stimme auf diesem Ton landet (advance); Durchgangstöne lösen so keinen Wechsel aus
            if (melodyNote >= 0)
            {
                out.addEvent (juce::MidiMessage::noteOff (melodyNoteChannel, melodyNote), pos);
                melodyNote = -1;
            }
            currentSung = m.getNoteNumber();
            startMelody (currentSung, m.getVelocity(), out, pos);
            if (currentSung == chordNote)
                pendingNote = -1;   // zurück auf dem Ton des klingenden Akkords: nichts zu wechseln
            else
            {
                pendingNote = currentSung;
                pendingVelocity = m.getVelocity();
                pendingAt = clock + pos;
            }
            publishDisplay (settings.melody ? currentSung : -1);
        }
        else if (m.isNoteOn())
        {
            // Wechsel atomar: erst alles Alte aus (Melodie und Akkord), dann den neuen Akkord vollständig an, zuletzt
            // die Melodie. So kann kein Note-Off des alten Akkords einen gleich hohen neuen Ton abschneiden.
            if (melodyNote >= 0)
            {
                out.addEvent (juce::MidiMessage::noteOff (melodyNoteChannel, melodyNote), pos);
                melodyNote = -1;
            }
            if (paletteActive < 0)
                stopChord (out, pos);
            currentSung = m.getNoteNumber();
            pendingNote = -1;
            startChord (currentSung, m.getVelocity(), out, pos);
            startMelody (currentSung, m.getVelocity(), out, pos);
        }
        else if (m.isNoteOff())
        {
            // Legato (neues Note-On vor dem Note-Off des alten Tons): Melodie und Akkord klingen weiter; erst das
            // Note-Off des zuletzt gesungenen Tons (Stimme aus) beendet sie
            if (m.getNoteNumber() == currentSung)
            {
                if (melodyNote >= 0)
                {
                    out.addEvent (juce::MidiMessage::noteOff (melodyNoteChannel, melodyNote), pos);
                    melodyNote = -1;
                }
                currentSung = -1;
                pendingNote = -1;
                if (paletteActive < 0)
                    stopChord (out, pos);
            }
        }
        else if (m.isPitchWheel())
        {
            // Hummingbird beim Gleiten: die alte Note klingt noch, das Pitch-Bend der Erkennung gilt schon dem neuen
            // Ton -> bis zur Landung zurückhalten
            if (settings.melody && ! (settings.melodyWaits && pendingNote >= 0))
                out.addEvent (juce::MidiMessage::pitchWheel (settings.melodyChannel, m.getPitchWheelValue()), pos);
        }
        else if (settings.melody)
        {
            auto copy = m;
            if (copy.getChannel() > 0)
                copy.setChannel (settings.melodyChannel);
            out.addEvent (copy, pos);
        }
    }
}

void ChordEngine::startMelody (int note, int velocity, juce::MidiBuffer& out, int pos)
{
    if (! settings.melody)
        return;
    // Dopplung nur bei der Melodie unterdrücken: spielt der Akkord denselben Ton auf demselben Kanal schon, klingt er
    // dort (der Akkord bleibt vollständig)
    if (settings.chordChannel == settings.melodyChannel)
        for (int i = 0; i < soundingCount; ++i)
            if (sounding[(size_t) i] == note)
                return;
    melodyNote = note;
    melodyNoteChannel = settings.melodyChannel;
    out.addEvent (juce::MidiMessage::noteOn (melodyNoteChannel, melodyNote, (juce::uint8) juce::jlimit (1, 127, velocity)), pos);
}

void ChordEngine::advance (int numSamples, juce::MidiBuffer& out)
{
    if (pendingNote >= 0 && pendingAt + settings.slideHoldSamples < clock + numSamples)
    {
        // gelandet: Akkord zum Zielton, atomar (alle alten aus, alle neuen an); die Melodie klingt schon
        const int pos = (int) juce::jlimit ((juce::int64) 0, (juce::int64) numSamples - 1, pendingAt + settings.slideHoldSamples - clock);
        const int note = pendingNote;
        pendingNote = -1;
        const bool moveMelody = settings.melodyWaits && melodyNote >= 0;
        if (moveMelody)
        {
            out.addEvent (juce::MidiMessage::noteOff (melodyNoteChannel, melodyNote), pos);
            melodyNote = -1;
        }
        if (paletteActive < 0 && settings.chords)
            startChord (note, pendingVelocity, out, pos);   // stoppt den alten Akkord zuerst
        if (moveMelody)
            startMelody (note, pendingVelocity, out, pos);
        publishDisplay (settings.melody ? note : -1);
    }
    clock += numSamples;
    outputMelody = melodyNote;
}

void ChordEngine::releaseAll (juce::MidiBuffer& out, int pos)
{
    currentSung = pendingNote = -1;
    outputMelody = -1;
    if (melodyNote >= 0)
        out.addEvent (juce::MidiMessage::noteOff (melodyNoteChannel, melodyNote), pos);
    melodyNote = -1;
    stopChord (out, pos);
    paletteActive = -1;
    paletteRequest = -1;
}
}
