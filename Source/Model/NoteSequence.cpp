#include "NoteSequence.h"
#include "../Dsp/ChordEngine.h"
#include "../Dsp/Harmony.h"
#include <algorithm>

namespace hb
{
std::vector<int> ChordEvent::pitches() const
{
    std::vector<int> p;
    if (isEmpty())
        return p;

    if (! custom.empty())
    {
        p = custom;
        std::sort (p.begin(), p.end());
        return p;
    }

    if (melody >= 0 && quality >= 0 && quality < harmony::numTypes)
    {
        int out[4] = {};
        const int count = harmony::voiceUnder (root, quality, melody, juce::jlimit (2, 4, notes), out);
        for (int i = 0; i < count; ++i)
            if (out[i] >= 0)
                p.push_back (out[i]);
        std::sort (p.begin(), p.end());
        return p;
    }

    for (int step : chords::intervalsOf (juce::jmax (0, quality)))
        p.push_back (48 + (((root % 12) + 12) % 12) + step);
    return p;
}

double NoteSequence::lengthInBeats() const noexcept
{
    double end = 0.0;
    for (const auto& n : notes)
        end = std::max (end, n.end());
    return end;
}

juce::ValueTree NoteSequence::toValueTree() const
{
    juce::ValueTree tree ("Sequence");
    tree.setProperty ("bpm", bpm, nullptr);
    tree.setProperty ("audioOffset", audioOffset, nullptr);

    for (const auto& n : notes)
    {
        juce::ValueTree note ("Note");
        note.setProperty ("p", n.pitch, nullptr);
        note.setProperty ("s", n.start, nullptr);
        note.setProperty ("l", n.length, nullptr);
        note.setProperty ("v", n.velocity, nullptr);
        tree.appendChild (note, nullptr);
    }

    for (const auto& c : chords)
    {
        juce::ValueTree chord ("Chord");
        chord.setProperty ("s", c.start, nullptr);
        chord.setProperty ("l", c.length, nullptr);
        chord.setProperty ("r", c.root, nullptr);
        chord.setProperty ("q", c.quality, nullptr);
        if (c.melody >= 0)
        {
            chord.setProperty ("m", c.melody, nullptr);
            chord.setProperty ("n", c.notes, nullptr);
        }
        if (! c.custom.empty())
        {
            juce::StringArray tones;
            for (int t : c.custom) tones.add (juce::String (t));
            chord.setProperty ("c", tones.joinIntoString (","), nullptr);
        }
        tree.appendChild (chord, nullptr);
    }

    for (const auto& n : drums)
    {
        juce::ValueTree note ("Drum");
        note.setProperty ("p", n.pitch, nullptr);
        note.setProperty ("s", n.start, nullptr);
        note.setProperty ("l", n.length, nullptr);
        note.setProperty ("v", n.velocity, nullptr);
        tree.appendChild (note, nullptr);
    }

    return tree;
}

NoteSequence NoteSequence::fromValueTree (const juce::ValueTree& tree)
{
    NoteSequence s;
    s.bpm = juce::jlimit (20.0, 400.0, (double) tree.getProperty ("bpm", 120.0));
    s.audioOffset = (double) tree.getProperty ("audioOffset", 0.0);

    for (const auto& child : tree)
    {
        if (child.hasType ("Chord"))
        {
            ChordEvent c;
            c.start = juce::jmax (0.0, (double) child.getProperty ("s", 0.0));
            c.length = juce::jmax (0.05, (double) child.getProperty ("l", 4.0));
            c.root = juce::jlimit (-1, 11, (int) child.getProperty ("r", 0));
            c.quality = juce::jlimit (-1, chords::numQualities - 1, (int) child.getProperty ("q", 0));
            c.melody = juce::jlimit (-1, 127, (int) child.getProperty ("m", -1));
            c.notes = juce::jlimit (2, 4, (int) child.getProperty ("n", 3));
            for (const auto& t : juce::StringArray::fromTokens (child.getProperty ("c", "").toString(), ",", ""))
                if (t.isNotEmpty())
                    c.custom.push_back (juce::jlimit (0, 127, t.getIntValue()));
            s.chords.push_back (c);
            continue;
        }

        const bool drum = child.hasType ("Drum");
        if (! child.hasType ("Note") && ! drum)
            continue;

        Note n;
        n.pitch = juce::jlimit (0, 127, (int) child.getProperty ("p", 60));
        n.start = juce::jmax (0.0, (double) child.getProperty ("s", 0.0));
        n.length = juce::jmax (0.01, (double) child.getProperty ("l", 1.0));
        n.velocity = juce::jlimit (1, 127, (int) child.getProperty ("v", 100));
        (drum ? s.drums : s.notes).push_back (n);
    }

    sequence::sort (s.notes);
    sequence::sort (s.drums);
    return s;
}

namespace sequence
{
void sort (std::vector<Note>& notes)
{
    std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b)
    {
        return a.start != b.start ? a.start < b.start : a.pitch < b.pitch;
    });
}

std::vector<Note> fromTimedNotes (const std::vector<TimedNote>& timed, double bpm, double offsetBeats)
{
    std::vector<Note> notes;
    const double beatsPerSecond = bpm / 60.0;

    for (const auto& t : timed)
    {
        Note n;
        n.pitch = t.pitch;
        n.start = offsetBeats + t.start * beatsPerSecond;
        n.length = std::max (0.01, (t.end - t.start) * beatsPerSecond);
        n.velocity = t.velocity;
        notes.push_back (n);
    }

    sort (notes);
    return notes;
}

void quantize (std::vector<Note>& notes, double grid, bool lengthsToo, double strength)
{
    if (grid <= 0.0)
        return;

    for (auto& n : notes)
    {
        const double end = n.end();
        const double target = std::round (n.start / grid) * grid;
        n.start += (target - n.start) * strength;

        double newEnd = lengthsToo ? std::round (end / grid) * grid : end;
        if (lengthsToo)
            newEnd = end + (newEnd - end) * strength;

        n.length = std::max (lengthsToo ? grid * strength + (1.0 - strength) * 0.01 : 0.01, newEnd - n.start);
    }

    sort (notes);
    removeOverlaps (notes);
}

int snapToScale (std::vector<Note>& notes, int root, int scaleType)
{
    int moved = 0;
    for (auto& n : notes)
    {
        const int snapped = juce::jlimit (0, 127, scales::nearest ((float) n.pitch, root, scaleType));
        if (snapped != n.pitch)
        {
            n.pitch = snapped;
            ++moved;
        }
    }

    removeOverlaps (notes);
    return moved;
}

void transpose (std::vector<Note>& notes, int semitones)
{
    for (auto& n : notes)
        n.pitch = juce::jlimit (0, 127, n.pitch + semitones);
}

void removeOverlaps (std::vector<Note>& notes)
{
    sort (notes);

    for (size_t i = 0; i < notes.size(); ++i)
    {
        for (size_t j = i + 1; j < notes.size() && notes[j].start < notes[i].end(); ++j)
        {
            if (notes[j].pitch != notes[i].pitch)
                continue;

            if (notes[j].start <= notes[i].start + 1.0e-6)
            {
                // gleiche Startzeit: längere behalten
                notes[i].length = std::max (notes[i].length, notes[j].length);
                notes.erase (notes.begin() + (std::ptrdiff_t) j);
                --j;
            }
            else
            {
                notes[i].length = notes[j].start - notes[i].start;
            }
        }
    }
}

juce::MidiFile toMidiFile (const NoteSequence& seq, int ppq, Channels ch)
{
    juce::MidiMessageSequence track;

    auto name = juce::MidiMessage::textMetaEvent (3, "Critter Band");
    name.setTimeStamp (0.0);
    track.addEvent (name);

    auto tempo = juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / seq.bpm));
    tempo.setTimeStamp (0.0);
    track.addEvent (tempo);

    auto timeSig = juce::MidiMessage::timeSignatureMetaEvent (4, 4);
    timeSig.setTimeStamp (0.0);
    track.addEvent (timeSig);

    for (const auto& n : seq.notes)
    {
        const double on = std::round (n.start * ppq);
        const double off = std::max (on + 1.0, std::round (n.end() * ppq));

        auto noteOn = juce::MidiMessage::noteOn (ch.melody, n.pitch, (juce::uint8) n.velocity);
        noteOn.setTimeStamp (on);
        auto noteOff = juce::MidiMessage::noteOff (ch.melody, n.pitch);
        noteOff.setTimeStamp (off);
        track.addEvent (noteOn);
        track.addEvent (noteOff);
    }

    track.sort();
    track.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (ppq);
    file.addTrack (track);

    // Akkordspur: eigene Spur auf Kanal 2 (FL legt dafür einen eigenen Kanal an)
    if (! seq.chords.empty())
    {
        juce::MidiMessageSequence chordTrack;
        auto chordName = juce::MidiMessage::textMetaEvent (3, "Critter Band Chords");
        chordName.setTimeStamp (0.0);
        chordTrack.addEvent (chordName);

        for (const auto& c : seq.chords)
        {
            const double on = std::round (c.start * ppq);
            const double off = std::max (on + 1.0, std::round (c.end() * ppq) - 1.0);
            for (int p : c.pitches())
            {
                auto noteOn = juce::MidiMessage::noteOn (ch.chords, p, (juce::uint8) 80);
                noteOn.setTimeStamp (on);
                auto noteOff = juce::MidiMessage::noteOff (ch.chords, p);
                noteOff.setTimeStamp (off);
                chordTrack.addEvent (noteOn);
                chordTrack.addEvent (noteOff);
            }
        }
        chordTrack.sort();
        chordTrack.updateMatchedPairs();
        file.addTrack (chordTrack);
    }

    // Drum-Spur des Froschs: eigene Spur auf Kanal 10
    if (! seq.drums.empty())
    {
        juce::MidiMessageSequence drumTrack;
        auto drumName = juce::MidiMessage::textMetaEvent (3, "Critter Band Drums");
        drumName.setTimeStamp (0.0);
        drumTrack.addEvent (drumName);

        for (const auto& n : seq.drums)
        {
            const double on = std::round (n.start * ppq);
            const double off = std::max (on + 1.0, std::round (n.end() * ppq));
            auto noteOn = juce::MidiMessage::noteOn (ch.drums, n.pitch, (juce::uint8) n.velocity);
            noteOn.setTimeStamp (on);
            auto noteOff = juce::MidiMessage::noteOff (ch.drums, n.pitch);
            noteOff.setTimeStamp (off);
            drumTrack.addEvent (noteOn);
            drumTrack.addEvent (noteOff);
        }
        drumTrack.sort();
        drumTrack.updateMatchedPairs();
        file.addTrack (drumTrack);
    }
    return file;
}

std::vector<ChordEvent> chordsPerNote (const std::vector<Note>& notes, int keyRoot, int scale, bool four)
{
    std::vector<ChordEvent> result;
    result.reserve (notes.size());
    for (const auto& n : notes)
    {
        const auto [r, t] = harmony::chordForMelody (n.pitch, keyRoot, scale, four);
        ChordEvent c;
        c.start = n.start;
        c.length = n.length;
        c.root = r;
        c.quality = t;
        c.melody = n.pitch;
        c.notes = four ? 4 : 3;
        result.push_back (c);
    }
    return result;
}

void setChordSize (std::vector<ChordEvent>& chords, bool four)
{
    for (auto& c : chords)
    {
        c.notes = four ? 4 : 3;
        c.custom.clear();   // neue Tonzahl: Töne wieder aus Grundton und Art
    }
}

void syncChords (NoteSequence& seq, int keyRoot, int scale, bool four)
{
    std::vector<ChordEvent> result;
    std::vector<bool> used (seq.chords.size(), false);
    for (const auto& n : seq.notes)
    {
        int found = -1;
        for (size_t i = 0; i < seq.chords.size() && found < 0; ++i)
            if (! used[i] && seq.chords[i].melody == n.pitch && std::abs (seq.chords[i].start - n.start) < 1.0e-6)
                found = (int) i;
        if (found >= 0)
        {
            used[(size_t) found] = true;
            auto c = seq.chords[(size_t) found];
            c.length = n.length;   // Länge folgt der Note
            result.push_back (c);
        }
        else
        {
            auto generated = chordsPerNote ({ n }, keyRoot, scale, four);
            result.push_back (generated.front());
        }
    }
    for (size_t i = 0; i < seq.chords.size(); ++i)
        if (! used[i] && seq.chords[i].melody < 0)
            result.push_back (seq.chords[i]);   // ältere Akkordspur ohne Melodie: bleibt
    std::stable_sort (result.begin(), result.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    seq.chords = std::move (result);
}

std::pair<int, int> identifyChord (const std::vector<int>& pitches)
{
    if (pitches.empty())
        return { -1, -1 };
    int mask = 0;
    for (int p : pitches)
        mask |= 1 << (((p % 12) + 12) % 12);

    // tiefster Ton zuerst als Grundton versuchen, dann die übrigen; einfache Arten vor erweiterten
    std::vector<int> roots;
    roots.push_back (((*std::min_element (pitches.begin(), pitches.end()) % 12) + 12) % 12);
    for (int r = 0; r < 12; ++r)
        if (((mask >> r) & 1) && r != roots.front())
            roots.push_back (r);
    for (int q = 0; q < chords::numQualities; ++q)
        for (int r : roots)
        {
            int m = 0;
            for (int step : chords::intervalsOf (q))
                m |= 1 << ((r + step) % 12);
            if (m == mask)
                return { r, q };
        }
    return { roots.front(), -1 };
}

std::vector<KeySuggestion> suggestKeys (const std::vector<Note>& notes, int maxCount)
{
    std::vector<KeySuggestion> out;
    if (notes.empty())
        return out;

    float weight[12] = {}, total = 0.0f;
    for (const auto& n : notes)
    {
        const float w = (float) juce::jmax (0.05, n.length);
        weight[((n.pitch % 12) + 12) % 12] += w;
        total += w;
    }
    const int firstPc = ((notes.front().pitch % 12) + 12) % 12, lastPc = ((notes.back().pitch % 12) + 12) % 12;

    // Kandidaten: alle Grundtöne in Dur und Moll, dazu die Kirchentonarten und harmonisch Moll
    const int types[] = { scales::major, scales::minor, scales::dorian, scales::mixolydian, scales::phrygian,
                          scales::lydian, scales::harmonicMinor };
    struct Scored { KeySuggestion s; float score; };
    std::vector<Scored> all;
    for (int t : types)
        for (int r = 0; r < 12; ++r)
        {
            float in = 0.0f;
            for (int pc = 0; pc < 12; ++pc)
                if (scales::contains (pc, r, t))
                    in += weight[pc];
            const float fit = in / juce::jmax (0.001f, total);
            // Grundton oft und am Anfang/Ende gesungen: wahrscheinlicher; Dur/Moll vor den Modi
            float score = fit + 0.06f * weight[r] / juce::jmax (0.001f, total)
                        + (lastPc == r ? 0.03f : 0.0f) + (firstPc == r ? 0.015f : 0.0f)
                        + (t == scales::major || t == scales::minor ? 0.01f : 0.0f);
            all.push_back ({ { r, t, fit }, score });
        }
    std::stable_sort (all.begin(), all.end(), [] (const auto& a, const auto& b) { return a.score > b.score; });

    // gleicher Tonvorrat (z.B. C-Dur, a-Moll, D-Dorisch ...): nur Dur und paralleles Moll zeigen, Modi nur, wenn
    // ihr Tonvorrat noch nicht vorkommt; so stehen auch die nächstbesten anderen Tonarten in der Liste
    const auto maskOf = [] (int root, int scale)
    {
        int m = 0;
        for (int pc = 0; pc < 12; ++pc)
            if (scales::contains (pc, root, scale)) m |= 1 << pc;
        return m;
    };
    std::vector<std::pair<int, int>> seen;   // Tonvorrat, Anzahl
    for (const auto& a : all)
    {
        if ((int) out.size() >= maxCount)
            break;
        if (a.s.fit < 0.6f && ! out.empty())
            break;
        const int mask = maskOf (a.s.root, a.s.scale);
        auto it = std::find_if (seen.begin(), seen.end(), [mask] (const auto& p) { return p.first == mask; });
        const bool majorMinor = a.s.scale == scales::major || a.s.scale == scales::minor;
        if (it != seen.end() && (! majorMinor || it->second >= 2))
            continue;
        if (it == seen.end()) seen.push_back ({ mask, 1 });
        else                  ++it->second;
        out.push_back (a.s);
    }
    return out;
}

std::vector<ChordEvent> chordsFromMelody (const std::vector<Note>& notes, int keyRoot, int scale, double segmentBeats, bool seventh)
{
    std::vector<ChordEvent> result;
    if (notes.empty() || segmentBeats <= 0.0)
        return result;

    double end = 0.0;
    for (const auto& n : notes)
        end = std::max (end, n.end());

    // Kandidaten: die sieben Stufenakkorde der Tonart (Pentatonik: ihr Dur/Moll)
    struct Candidate { int root, quality; juce::Array<int> pcs; int degree; };
    std::vector<Candidate> candidates;
    {
        const bool minorKey = scale == scales::minor || scale == scales::minorPentatonic;
        const int steps[7] = { 0, 2, minorKey ? 3 : 4, 5, 7, minorKey ? 8 : 9, minorKey ? 10 : 11 };
        for (int d = 0; d < 7; ++d)
        {
            const auto [r, q] = chords::diatonicChord (keyRoot + steps[d], keyRoot, scale, seventh);
            juce::Array<int> pcs;
            for (int i : chords::intervalsOf (q))
                pcs.add ((r + i) % 12);
            candidates.push_back ({ r, q, pcs, d });
        }
    }

    // häufige Stufen bei Gleichstand bevorzugen: I, V, IV, vi, ii, iii, vii
    const float preference[7] = { 0.30f, 0.10f, 0.04f, 0.20f, 0.25f, 0.15f, 0.0f };

    int previous = 0;
    for (double t = 0.0; t < end - 1.0e-9; t += segmentBeats)
    {
        float weight[12] = {};
        bool any = false;
        for (const auto& n : notes)
        {
            const double overlap = std::min (n.end(), t + segmentBeats) - std::max (n.start, t);
            if (overlap <= 0.0)
                continue;
            float w = (float) overlap;
            if (n.start <= t + 1.0e-6 || std::abs (std::fmod (n.start - t, segmentBeats)) < 1.0e-6)
                w *= 1.5f;   // betonter Anfang des Abschnitts
            weight[((n.pitch % 12) + 12) % 12] += w;
            any = true;
        }

        int best = previous;
        if (any)
        {
            float bestScore = -1.0e9f;
            for (int c = 0; c < (int) candidates.size(); ++c)
            {
                float score = 0.0f, total = 0.0f;
                for (int pc = 0; pc < 12; ++pc)
                {
                    total += weight[pc];
                    if (candidates[(size_t) c].pcs.contains (pc))
                        score += weight[pc];
                }
                score = score / std::max (0.001f, total) + preference[candidates[(size_t) c].degree] * 0.2f;
                if (c == previous) score += 0.02f;   // nicht ohne Grund wechseln
                if (score > bestScore) { bestScore = score; best = c; }
            }
        }
        previous = best;

        const auto& cand = candidates[(size_t) best];
        if (! result.empty() && result.back().root == cand.root && result.back().quality == cand.quality
            && std::abs (result.back().end() - t) < 1.0e-6)
            result.back().length += segmentBeats;
        else
            result.push_back ({ t, segmentBeats, cand.root, cand.quality });
    }

    return result;
}

bool writeMidiFile (const NoteSequence& seq, const juce::File& target, Channels ch)
{
    const auto file = toMidiFile (seq, 960, ch);
    target.deleteFile();
    juce::FileOutputStream out (target);
    return out.openedOk() && file.writeTo (out, 1);
}

bool readMidiFile (const juce::File& source, NoteSequence& seq)
{
    juce::FileInputStream in (source);
    juce::MidiFile file;

    if (! in.openedOk() || ! file.readFrom (in))
        return false;

    const int ppq = file.getTimeFormat();
    if (ppq <= 0)
        return false;

    seq = {};
    juce::MidiMessageSequence tempos;
    file.findAllTempoEvents (tempos);
    if (tempos.getNumEvents() > 0)
        seq.bpm = 60.0 / tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote();

    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence track (*file.getTrack (t));
        track.updateMatchedPairs();

        for (auto* e : track)
        {
            if (! e->message.isNoteOn() || e->noteOffObject == nullptr || e->message.getChannel() == 2)
                continue;   // Kanal 2 = Akkordspur, nicht die Melodie

            if (e->message.getChannel() == 10)
            {
                Note d;
                d.pitch = e->message.getNoteNumber();
                d.velocity = e->message.getVelocity();
                d.start = e->message.getTimeStamp() / ppq;
                d.length = juce::jmax (0.05, (e->noteOffObject->message.getTimeStamp() - e->message.getTimeStamp()) / ppq);
                seq.drums.push_back (d);
                continue;   // Kanal 10 = Drums des Froschs
            }

            Note n;
            n.pitch = e->message.getNoteNumber();
            n.velocity = e->message.getVelocity();
            n.start = e->message.getTimeStamp() / ppq;
            n.length = (e->noteOffObject->message.getTimeStamp() - e->message.getTimeStamp()) / ppq;
            seq.notes.push_back (n);
        }
    }

    sort (seq.notes);
    sort (seq.drums);
    return true;
}
}
}
