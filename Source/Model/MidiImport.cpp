#include "MidiImport.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace hb::midiimport
{
bool read (const juce::MidiFile& file, std::vector<ImportedNote>& out)
{
    const int ppq = file.getTimeFormat();
    if (ppq <= 0)
        return false;

    out.clear();
    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence track (*file.getTrack (t));
        track.updateMatchedPairs();
        for (auto* e : track)
        {
            if (! e->message.isNoteOn() || e->noteOffObject == nullptr)
                continue;
            ImportedNote n;
            n.channel = e->message.getChannel();
            n.note.pitch = e->message.getNoteNumber();
            n.note.velocity = juce::jlimit (1, 127, (int) e->message.getVelocity());
            n.note.start = e->message.getTimeStamp() / ppq;
            n.note.length = juce::jmax (0.01, (e->noteOffObject->message.getTimeStamp() - e->message.getTimeStamp()) / ppq);
            out.push_back (n);
        }
    }
    std::stable_sort (out.begin(), out.end(), [] (const auto& a, const auto& b) { return a.note.start < b.note.start; });
    return true;
}

bool read (const juce::File& source, std::vector<ImportedNote>& out)
{
    juce::FileInputStream in (source);
    juce::MidiFile file;
    return in.openedOk() && file.readFrom (in) && read (file, out);
}

namespace
{
    double snap (double beat, double grid)   { return grid > 0.0 ? std::round (beat / grid) * grid : beat; }

    /** Noten nach (gerundetem) Einsatz gruppiert: gleichzeitige Töne in einer Gruppe, Gruppen zeitlich sortiert. */
    std::vector<std::vector<Note>> groups (const std::vector<Note>& notes, double grid)
    {
        std::map<long long, std::vector<Note>> byStart;
        for (auto n : notes)
        {
            n.start = snap (n.start, grid);
            byStart[std::llround (n.start / std::max (grid, 1.0e-3))].push_back (n);
        }
        std::vector<std::vector<Note>> out;
        for (auto& [k, g] : byStart)
        {
            std::sort (g.begin(), g.end(), [] (const Note& a, const Note& b) { return a.pitch < b.pitch; });
            g.erase (std::unique (g.begin(), g.end(), [] (const Note& a, const Note& b) { return a.pitch == b.pitch; }), g.end());
            out.push_back (g);
        }
        return out;
    }

    /** Länge einer Gruppe: längster Ton, gekürzt bis zum nächsten Einsatz, mindestens ein Rasterschritt. */
    double groupLength (const std::vector<std::vector<Note>>& gs, size_t i, double grid)
    {
        double len = 0.0;
        for (const auto& n : gs[i])
            len = std::max (len, n.length);
        len = std::max (grid, snap (len, grid));
        if (i + 1 < gs.size())
            len = std::min (len, gs[i + 1].front().start - gs[i].front().start);
        return std::max (grid > 0.0 ? grid : 0.05, len);
    }

    bool overlaps (double start, double end, double from, double to)   { return start < to - 1.0e-9 && end > from + 1.0e-9; }

    int drumFor (int pitch, const Options& o)
    {
        if (pitch == o.kick || pitch == 35 || pitch == 36) return o.kick;
        if (pitch == o.snare || (pitch >= 37 && pitch <= 40)) return o.snare;
        if (pitch == o.hat || pitch == 42 || pitch == 44 || pitch == 46 || (pitch >= 49 && pitch <= 59)) return o.hat;
        return pitch < 38 ? o.kick : pitch < 42 ? o.snare : o.hat;
    }
}

NoteSequence apply (const NoteSequence& current, const std::vector<ImportedNote>& in, Target target, double atBeat,
                    const Options& o, bool* followMelody)
{
    if (followMelody != nullptr)
        *followMelody = target != Target::drums;

    std::vector<Note> drumsIn, chordIn, melodyIn, others;
    for (const auto& n : in)
    {
        if (n.channel == o.drumChannel)        drumsIn.push_back (n.note);
        else if (n.channel == o.chordChannel)  chordIn.push_back (n.note);
        else if (n.channel == o.melodyChannel) melodyIn.push_back (n.note);
        else                                   others.push_back (n.note);
    }
    std::vector<Note> lead (melodyIn);
    lead.insert (lead.end(), others.begin(), others.end());

    std::vector<Note> source;
    if (target == Target::drums)        source = drumsIn.empty() ? lead : drumsIn;
    else if (target == Target::melody)  source = lead.empty() ? chordIn : lead;
    else                                { source = lead; source.insert (source.end(), chordIn.begin(), chordIn.end()); }
    if (target == Target::drums && source.empty())
        source = chordIn;
    if (source.empty())
        return current;

    // Verschiebung: leere ganze Takte am Anfang fallen weg, der Inhalt beginnt an der Ablagestelle
    double first = 1.0e12;
    for (const auto& n : source)
        first = std::min (first, n.start);
    const double bar = o.barLength > 0.0 ? o.barLength : 4.0;
    const double shift = snap (std::max (0.0, atBeat), o.grid) - std::floor (first / bar + 1.0e-9) * bar;
    const auto moved = [shift] (std::vector<Note> v) { for (auto& n : v) n.start += shift; return v; };

    NoteSequence out = current;

    if (target == Target::drums)
    {
        std::vector<Note> hits;
        for (auto n : moved (source))
        {
            n.pitch = drumFor (n.pitch, o);
            n.start = snap (n.start, o.grid);
            n.length = std::max (o.grid * 0.5, 0.1);
            if (n.start < 0.0)
                continue;
            if (std::none_of (hits.begin(), hits.end(), [&n] (const Note& h) { return h.pitch == n.pitch && std::abs (h.start - n.start) < 1.0e-6; }))
                hits.push_back (n);
        }
        if (hits.empty())
            return current;
        double from = 1.0e12, to = 0.0;
        for (const auto& h : hits) { from = std::min (from, h.start); to = std::max (to, h.end()); }
        out.drums.erase (std::remove_if (out.drums.begin(), out.drums.end(), [&] (const Note& d) { return overlaps (d.start, d.end(), from, to); }), out.drums.end());
        out.drums.insert (out.drums.end(), hits.begin(), hits.end());
        sequence::sort (out.drums);
        return out;
    }

    // Melodie bzw. Akkorde: nach Einsatz gruppieren
    const auto leadGroups = groups (moved (target == Target::chords ? lead : source), o.grid);
    std::vector<Note> melody;
    std::vector<ChordEvent> chords;

    if (target == Target::chords && ! chordIn.empty())
    {
        // aus Critter Band selbst: Akkord-Kanal 1:1, die Melodie dazu aus der Melodiespur
        const auto chordGroups = groups (moved (chordIn), o.grid);
        for (size_t i = 0; i < leadGroups.size(); ++i)
        {
            auto top = leadGroups[i].back();
            top.length = groupLength (leadGroups, i, o.grid);
            melody.push_back (top);
        }
        for (size_t i = 0; i < chordGroups.size(); ++i)
        {
            ChordEvent c;
            c.start = chordGroups[i].front().start;
            c.length = groupLength (chordGroups, i, o.grid);
            for (const auto& n : chordGroups[i])
                c.custom.push_back (n.pitch);
            for (const auto& m : melody)
                if (std::abs (m.start - c.start) < 1.0e-6)
                    c.melody = m.pitch;
            auto all = c.custom;
            if (c.melody >= 0)
                all.push_back (c.melody);
            const auto [root, quality] = sequence::identifyChord (all);
            c.root = root >= 0 ? root : (((all.front() % 12) + 12) % 12);
            c.quality = quality;
            c.notes = juce::jlimit (3, 4, (int) all.size());
            chords.push_back (c);
        }
    }
    else
    {
        const bool polyphonic = target == Target::chords
                             && std::any_of (leadGroups.begin(), leadGroups.end(), [] (const auto& g) { return g.size() >= 2; });
        for (size_t i = 0; i < leadGroups.size(); ++i)
        {
            const auto& g = leadGroups[i];
            auto top = g.back();
            top.length = groupLength (leadGroups, i, o.grid);
            melody.push_back (top);
            if (polyphonic && g.size() >= 2)
            {
                // Akkord: höchster Ton = Melodie, die übrigen = Akkordtöne (frei, wie von Hand verschoben)
                ChordEvent c;
                c.start = top.start;
                c.length = top.length;
                c.melody = top.pitch;
                std::vector<int> all;
                for (const auto& n : g)
                {
                    all.push_back (n.pitch);
                    if (n.pitch != top.pitch)
                        c.custom.push_back (n.pitch);
                }
                const auto [root, quality] = sequence::identifyChord (all);
                c.root = root >= 0 ? root : (((all.front() % 12) + 12) % 12);
                c.quality = quality;
                c.notes = juce::jlimit (3, 4, (int) all.size());
                chords.push_back (c);
            }
            // einzelne Töne: Akkord entsteht automatisch (syncChords in setSequence), also harmonisiert
        }
    }

    melody.erase (std::remove_if (melody.begin(), melody.end(), [] (const Note& n) { return n.start < 0.0; }), melody.end());
    if (melody.empty() && chords.empty())
        return current;

    double from = 1.0e12, to = 0.0;
    for (const auto& n : melody) { from = std::min (from, n.start); to = std::max (to, n.end()); }
    for (const auto& c : chords) { from = std::min (from, c.start); to = std::max (to, c.end()); }

    // Spur des Ziels in diesem Bereich ersetzen (Akkorde hängen an der Melodie: beide)
    out.notes.erase (std::remove_if (out.notes.begin(), out.notes.end(), [&] (const Note& n) { return overlaps (n.start, n.end(), from, to); }), out.notes.end());
    out.chords.erase (std::remove_if (out.chords.begin(), out.chords.end(), [&] (const ChordEvent& c) { return overlaps (c.start, c.end(), from, to); }), out.chords.end());
    out.notes.insert (out.notes.end(), melody.begin(), melody.end());
    out.chords.insert (out.chords.end(), chords.begin(), chords.end());
    sequence::sort (out.notes);
    std::stable_sort (out.chords.begin(), out.chords.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    return out;
}
}
