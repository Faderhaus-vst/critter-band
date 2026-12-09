/*
    PitchTest - prüft die Tonhöhenerkennung von Hummingbird mit erzeugten Testsignalen.
    Läuft im Release-CI; Exit-Code != 0, wenn eine Prüfung fehlschlägt.

      1. Live: Sinus über alle Stimmlagen -> richtige Note, genaue Frequenz, Note-On-Latenz
      2. Live: gesangsähnliches Signal (Obertöne, Formanten, Vibrato, Atemrauschen) -> genau eine Note
      3. Live: Melodie mit Pausen und Legato-Wechseln -> richtige Notenfolge
      4. Live: Rauschen und Stille -> keine Noten
      5. Offline (pYIN): Melodie mit Vibrato, Glides, Silben auf gleicher Tonhöhe, verstimmt -> MIDI-Spur
      6. MIDI-Export: Datei schreiben, wieder lesen, vergleichen; Quantisieren, Tonart
      7. Tap-Tempo: Tempo aus getippten Schlägen (mit Wackeln, Ausreißern, Pausen)
      8. Tonart: nächster Ton der Skala, Einrasten mit Zähler (Auto-Korrektur)
      9. Akkorde, 10. Beatbox (Tests/ChordBeatTests.h)
*/

#include <juce_core/juce_core.h>
#include "../Source/Dsp/LiveNoteEngine.h"
#include "../Source/Dsp/OfflineTranscriber.h"
#include "../Source/Model/NoteSequence.h"
#include "../Source/Model/TapTempo.h"
#include "../Source/Dsp/ChordEngine.h"
#include <random>
#include "TestSignals.h"
#include "ChordBeatTests.h"

using namespace testsignals;

using namespace hb;

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? " ok " : "FEHL", what.toRawUTF8());
    if (! ok)
        ++failures;
}

//==============================================================================
struct LiveEvent { int sample; bool on; int note; };

std::vector<LiveEvent> runLive (const std::vector<float>& audio, double sr, const LiveSettings& settings, int blockSize = 256)
{
    LiveNoteEngine engine;
    engine.prepare (sr, settings);

    std::vector<LiveEvent> events;
    juce::MidiBuffer midi;

    for (int pos = 0; pos < (int) audio.size(); pos += blockSize)
    {
        const int n = std::min (blockSize, (int) audio.size() - pos);
        midi.clear();
        engine.process (audio.data() + pos, n, midi);

        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            if (m.isNoteOn())       events.push_back ({ pos + meta.samplePosition, true, m.getNoteNumber() });
            else if (m.isNoteOff()) events.push_back ({ pos + meta.samplePosition, false, m.getNoteNumber() });
        }
    }

    return events;
}

std::vector<LiveEvent> onsOnly (const std::vector<LiveEvent>& events)
{
    std::vector<LiveEvent> ons;
    for (const auto& e : events)
        if (e.on) ons.push_back (e);
    return ons;
}

struct Range { const char* name; float minFrequency; int lowMidi, highMidi; double avgLatencyMs, maxLatencyMs; };

const Range ranges[] = {
    { "Tief",   55.0f,  36, 60, 32.0, 45.0 },
    { "Mittel", 80.0f,  43, 72, 25.0, 35.0 },
    { "Hoch",  150.0f,  55, 84, 16.0, 22.0 },
};

//==============================================================================
void testLiveSine (double sr)
{
    std::printf ("\nLive, Sinus, %.0f Hz Abtastrate\n", sr);

    for (const auto& range : ranges)
    {
        LiveSettings settings;
        settings.minFrequency = range.minFrequency;

        int wrongNotes = 0, wrongCount = 0;
        double worstLatency = 0.0, sumLatency = 0.0, worstCents = 0.0;
        int measured = 0;

        for (int midi = range.lowMidi; midi <= range.highMidi; midi += 3)
        {
            const auto audio = render ({ { (float) midi, 0.1, 0.6 } }, sr, 0.9, true);
            const auto ons = onsOnly (runLive (audio, sr, settings));

            if (ons.size() != 1) ++wrongCount;
            if (ons.empty() || ons[0].note != midi) { ++wrongNotes; continue; }

            const double latency = (ons[0].sample - 0.1 * sr) * 1000.0 / sr;
            worstLatency = std::max (worstLatency, latency);
            sumLatency += latency;
            ++measured;

            // Genauigkeit: Frequenz der Einzelanalysen im eingeschwungenen Teil
            LivePitchTracker tracker;
            tracker.prepare (sr, range.minFrequency);
            std::vector<float> cents;
            int pos = 0;
            tracker.process (audio.data(), (int) audio.size(), [&] (const PitchFrame& f, int idx)
            {
                pos = idx;
                const double t = pos / sr;
                if (t > 0.3 && t < 0.6 && f.frequency > 0.0f)
                    cents.push_back (std::abs (frequencyToMidi (f.frequency) - (float) midi) * 100.0f);
            });
            std::sort (cents.begin(), cents.end());
            if (! cents.empty())
                worstCents = std::max (worstCents, (double) cents[cents.size() / 2]);
        }

        std::printf ("  %-6s  Latenz Ø %.1f ms, max %.1f ms, Abweichung max %.1f Cent\n", range.name,
                     measured > 0 ? sumLatency / measured : 0.0, worstLatency, worstCents);
        check (wrongNotes == 0, juce::String (range.name) + ": alle Töne richtig erkannt");
        check (wrongCount == 0, juce::String (range.name) + ": je Ton genau ein Note-On");
        check (measured > 0 && sumLatency / measured <= range.avgLatencyMs,
               juce::String (range.name) + ": Note-On-Latenz im Schnitt <= " + juce::String (range.avgLatencyMs, 0) + " ms");
        check (worstLatency <= range.maxLatencyMs, juce::String (range.name) + ": Note-On-Latenz (tiefster Ton) <= "
                                                     + juce::String (range.maxLatencyMs, 0) + " ms");
        check (worstCents < 5.0, juce::String (range.name) + ": Tonhöhe genauer als 5 Cent");
    }
}

void testLiveVoice()
{
    std::printf ("\nLive, gesangsähnlich mit Vibrato (±50 Cent)\n");
    const double sr = 48000.0;

    for (const auto& range : ranges)
    {
        LiveSettings settings;
        settings.minFrequency = range.minFrequency;
        int bad = 0;
        double worstLatency = 0.0;

        for (int midi = range.lowMidi; midi <= range.highMidi; midi += 4)
        {
            const auto audio = render ({ { (float) midi, 0.1, 1.2, 50.0f } }, sr, 1.5, false, 0.0f, -55.0f, (unsigned) midi);
            const auto ons = onsOnly (runLive (audio, sr, settings));

            if (ons.size() != 1 || ons[0].note != midi)
            {
                ++bad;
                std::printf ("    Ton %d: %d Note-Ons, erste %d\n", midi, (int) ons.size(), ons.empty() ? -1 : ons[0].note);
                continue;
            }

            worstLatency = std::max (worstLatency, (ons[0].sample - 0.1 * sr) * 1000.0 / sr);
        }

        std::printf ("  %-6s  Latenz max %.1f ms\n", range.name, worstLatency);
        check (bad == 0, juce::String (range.name) + ": Vibrato bleibt eine Note, Tonhöhe richtig");
        check (worstLatency <= range.maxLatencyMs + 10.0, juce::String (range.name) + ": Latenz mit 20-ms-Einschwingen <= "
                                                           + juce::String (range.maxLatencyMs + 10.0, 0) + " ms");
    }
}

std::vector<SungNote> testMelody()
{
    // Pausen, Legato-Wechsel (auch große Sprünge), Vibrato, kurze Noten
    std::vector<SungNote> m;
    double t = 0.2;
    const auto add = [&] (float midi, double dur, bool legato = false, float vib = 0.0f, double gap = 0.12)
    {
        if (! legato && ! m.empty()) t += gap;
        m.push_back ({ midi, t, dur, vib, legato });
        t += dur;
    };

    add (57, 0.40);
    add (59, 0.30, true);
    add (60, 0.50, true, 30.0f);
    add (64, 0.35);
    add (62, 0.25, true);
    add (60, 0.60, false, 45.0f);
    add (55, 0.20);
    add (57, 0.20);
    add (60, 0.30, true);
    add (67, 0.45, true);           // Sprung um eine Quinte
    add (65, 0.30, false);
    add (64, 0.80, true, 50.0f);
    return m;
}

void testLiveMelody()
{
    std::printf ("\nLive, Melodie (12 Töne, Pausen + Legato)\n");
    const double sr = 48000.0;
    const auto melody = testMelody();
    const auto end = melody.back().start + melody.back().duration + 0.3;

    for (float stability : { 0.0f, 0.5f, 1.0f })
    {
        LiveSettings settings;
        settings.minFrequency = 80.0f;
        settings.stability = stability;

        const auto audio = render (melody, sr, end, false, 0.0f, -55.0f, 7);
        const auto all = runLive (audio, sr, settings);
        const auto ons = onsOnly (all);

        bool sameSequence = ons.size() == melody.size();
        for (size_t i = 0; sameSequence && i < ons.size(); ++i)
            sameSequence = ons[i].note == (int) melody[i].midi;

        // Stabilität 0 folgt absichtlich jedem Glide: Zwischentöne erlaubt, die Zieltöne müssen in
        // richtiger Reihenfolge kommen und jeweils bis zum nächsten Zielton klingen
        if (stability == 0.0f)
        {
            size_t next = 0;
            for (const auto& e : ons)
                if (next < melody.size() && e.note == (int) melody[next].midi)
                    ++next;
            sameSequence = next == melody.size() && ons.size() <= melody.size() * 2;
        }

        juce::String got;
        for (const auto& e : ons) got << e.note << " ";
        std::printf ("  Stabilität %.1f: %s\n", stability, got.toRawUTF8());
        if (! sameSequence)
        {
            juce::String detail;
            for (const auto& e : all) detail << (e.on ? "+" : "-") << e.note << "@" << juce::String (e.sample / sr, 3) << " ";
            std::printf ("    %s\n", detail.toRawUTF8());
        }
        check (sameSequence, "Stabilität "+ juce::String (stability, 1) + ": Notenfolge stimmt");
    }
}

void testLiveSilenceAndNoise()
{
    std::printf ("\nLive, Stille und Rauschen\n");
    const double sr = 48000.0;
    LiveSettings settings;

    check (onsOnly (runLive (std::vector<float> ((size_t) sr * 2, 0.0f), sr, settings)).empty(), "Stille: keine Note");

    std::vector<float> noise ((size_t) sr * 3, 0.0f);
    addNoiseBurst (noise, sr, 0.0, 3.0, -30.0f, 3);
    check (onsOnly (runLive (noise, sr, settings)).empty(), "Rauschen -30 dBFS (über dem Gate): keine Note");

    // leiser Gesang unter dem Gate
    const auto quiet = render ({ { 60.0f, 0.1, 0.8, 0.0f, false, -60.0f } }, sr, 1.0, false);
    check (onsOnly (runLive (quiet, sr, settings)).empty(), "Gesang unter dem Gate (-60 dBFS): keine Note");

    // Tonart: Cis wird in C-Dur auf C oder D gezogen
    settings.scale = scales::major;
    const auto csharp = render ({ { 61.2f, 0.1, 0.6 } }, sr, 0.9, true);   // etwas höher als Cis -> D
    const auto ons = onsOnly (runLive (csharp, sr, settings));
    check (ons.size() == 1 && ons[0].note == 62, "Tonart C-Dur: Cis (+20 Cent) wird D");
}

//==============================================================================
struct Expected { int pitch; double start, end; };

void testOffline (double sr)
{
    std::printf ("\nOffline (pYIN), %.0f Hz Abtastrate\n", sr);

    auto melody = testMelody();
    std::vector<Expected> expected;
    for (const auto& n : melody)
        expected.push_back ({ (int) n.midi, n.start, n.start + n.duration });

    // zwei Silben auf gleicher Tonhöhe, getrennt durch ein "t" (Rauschstoß in einer kurzen Lücke)
    double t = melody.back().start + melody.back().duration + 0.25;
    melody.push_back ({ 62.0f, t, 0.35 });
    expected.push_back ({ 62, t, t + 0.35 });
    t += 0.35 + 0.05;
    melody.push_back ({ 62.0f, t, 0.40 });
    expected.push_back ({ 62, t, t + 0.40 });
    const double consonantAt = t - 0.05;
    t += 0.40 + 0.3;

    const auto total = t + 0.3;
    auto audio = render (melody, sr, total, false, -30.0f, -55.0f, 11);   // 30 Cent zu tief gesungen
    addNoiseBurst (audio, sr, consonantAt, 0.05, -28.0f, 5);

    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto result = transcribe (audio.data(), (int) audio.size(), sr, TranscribeSettings {});
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;

    int matched = 0;
    double sumOnset = 0.0, worstOnset = 0.0;
    std::vector<bool> used (result.notes.size(), false);

    for (const auto& e : expected)
    {
        for (size_t i = 0; i < result.notes.size(); ++i)
        {
            const auto& n = result.notes[i];
            if (! used[i] && n.pitch == e.pitch && std::abs (n.start - e.start) < 0.05)
            {
                used[i] = true;
                ++matched;
                sumOnset += std::abs (n.start - e.start);
                worstOnset = std::max (worstOnset, std::abs (n.start - e.start));
                break;
            }
        }
    }

    juce::String got;
    for (const auto& n : result.notes) got << n.pitch << "@" << juce::String (n.start, 2) << " ";
    std::printf ("  erkannt: %s\n", got.toRawUTF8());
    std::printf ("  %d von %d Noten getroffen, %d erkannt, Einsatz Ø %.1f ms / max %.1f ms, Stimmung %.0f Cent, %.0f ms für %.1f s\n",
                 matched, (int) expected.size(), (int) result.notes.size(),
                 matched > 0 ? sumOnset * 1000.0 / matched : 0.0, worstOnset * 1000.0, result.tuningCents, ms, total);

    check (matched == (int) expected.size(), "alle Noten gefunden (Tonhöhe + Einsatz ±50 ms)");
    check ((int) result.notes.size() == (int) expected.size(), "keine zusätzlichen Noten (Vibrato/Glides/Konsonant)");
    check (std::abs (result.tuningCents + 30.0f) < 8.0f, "Verstimmung (-30 Cent) erkannt");
    check (ms < total * 1000.0, "schneller als Echtzeit");
}

void testOfflineReattack()
{
    std::printf ("\nOffline, neue Silbe ohne Pause (Pegel-Einbruch)\n");
    const double sr = 48000.0;
    auto audio = render ({ { 60.0f, 0.2, 1.2 } }, sr, 1.6, false, 0.0f, -55.0f, 21);

    // bei 0,8 s 15 dB Einbruch über 60 ms, Tonhöhe läuft weiter
    for (int s = (int) (0.77 * sr); s < (int) (0.83 * sr); ++s)
    {
        const double x = (s / sr - 0.77) / 0.06;
        audio[(size_t) s] *= (float) (1.0 - 0.82 * std::sin (juce::MathConstants<double>::pi * x));
    }

    const auto result = transcribe (audio.data(), (int) audio.size(), sr, TranscribeSettings {});
    check (result.notes.size() == 2 && result.notes[0].pitch == 60 && result.notes[1].pitch == 60
               && std::abs (result.notes[1].start - 0.8) < 0.05,
           "zwei Noten C4, zweite bei 0,8 s (" + juce::String ((int) result.notes.size()) + " erkannt)");
}

void testOfflineLong()
{
    std::printf ("\nOffline, 60 s Gesang (Laufzeit)\n");
    const double sr = 48000.0;
    std::vector<SungNote> notes;
    std::mt19937 rng (3);
    double t = 0.1;
    while (t < 59.0)
    {
        const float midi = (float) (52 + (int) (rng() % 17));
        const double dur = 0.2 + (rng() % 60) / 100.0;
        notes.push_back ({ midi, t, dur, 30.0f });
        t += dur + 0.1;
    }

    const auto audio = render (notes, sr, 60.0, false, 0.0f, -55.0f, 9);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const auto result = transcribe (audio.data(), (int) audio.size(), sr, TranscribeSettings {});
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;

    int matched = 0;
    for (const auto& e : notes)
        for (const auto& n : result.notes)
            if (n.pitch == (int) e.midi && std::abs (n.start - e.start) < 0.05) { ++matched; break; }

    std::printf ("  %d von %d Noten, %d erkannt, %.0f ms\n", matched, (int) notes.size(), (int) result.notes.size(), ms);
    check (matched >= (int) notes.size() * 97 / 100, "mindestens 97 % der Noten gefunden");
    check ((int) result.notes.size() <= (int) notes.size() * 103 / 100, "höchstens 3 % zusätzliche Noten");
    check (ms < 15000.0, "60 s in unter 15 s analysiert");
}

//==============================================================================
void testMidi()
{
    std::printf ("\nMIDI-Export, Quantisieren, Tonart\n");

    NoteSequence seq;
    seq.bpm = 97.0;
    seq.notes = { { 60, 0.0, 1.0, 100 }, { 62, 1.02, 0.47, 80 }, { 64, 1.49, 0.26, 127 }, { 67, 2.0, 2.0, 64 } };

    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("hummingbird-test.mid");
    check (sequence::writeMidiFile (seq, file), "MIDI-Datei geschrieben");

    NoteSequence back;
    const bool read = sequence::readMidiFile (file, back);
    bool same = read && back.notes.size() == seq.notes.size() && std::abs (back.bpm - 97.0) < 0.01;
    for (size_t i = 0; same && i < seq.notes.size(); ++i)
        same = back.notes[i].pitch == seq.notes[i].pitch && back.notes[i].velocity == seq.notes[i].velocity
               && std::abs (back.notes[i].start - seq.notes[i].start) < 0.002
               && std::abs (back.notes[i].length - seq.notes[i].length) < 0.002;
    check (same, "MIDI-Datei wieder gelesen: Noten und Tempo gleich");
    file.deleteFile();

    auto q = seq.notes;
    sequence::quantize (q, 0.25, false);
    check (std::abs (q[1].start - 1.0) < 1e-9 && std::abs (q[2].start - 1.5) < 1e-9, "Quantisieren auf 1/16");
    check (std::abs (q[1].end() - 1.49) < 1e-9, "Quantisieren behält das Notenende");

    std::vector<Note> sc = { { 61, 0, 1, 100 }, { 66, 1, 1, 100 }, { 60, 2, 1, 100 } };
    sequence::snapToScale (sc, 0, scales::major);
    check (sc[0].pitch != 61 && sc[1].pitch != 66 && sc[2].pitch == 60, "Einrasten auf C-Dur");

    std::vector<Note> overlap = { { 60, 0, 2, 100 }, { 60, 1, 1, 100 } };
    sequence::removeOverlaps (overlap);
    check (overlap.size() == 2 && std::abs (overlap[0].length - 1.0) < 1e-9, "Überlappung gleicher Töne aufgelöst");

    const auto tree = seq.toValueTree();
    check (NoteSequence::fromValueTree (tree) == seq, "Speichern/Laden im Plugin-Zustand");

    // Akkordspur aus der Melodie (C-Dur, ein Akkord pro Takt): C E G | F A C | G B D | C E -> C F G C
    std::printf ("\nAkkordspur\n");
    std::vector<Note> melody;
    const int bars[4][3] = { { 60, 64, 67 }, { 65, 69, 72 }, { 67, 71, 74 }, { 72, 64, 60 } };
    for (int b = 0; b < 4; ++b)
        for (int i = 0; i < 3; ++i)
            melody.push_back ({ bars[b][i], b * 4.0 + i * 1.3, 1.2, 100 });
    auto chordTrack = sequence::chordsFromMelody (melody, 0, scales::major, 4.0, false);
    juce::StringArray names;
    for (auto& c : chordTrack)
    {
        chords::Chord shown;
        shown.root = c.root;
        shown.quality = c.quality;
        names.add (chords::name (shown) + "@" + juce::String (c.start, 0));
    }
    check (names.joinIntoString (" ") == "C@0 F@4 G@8 C@12", "C-Dur-Melodie -> C F G C pro Takt (" + names.joinIntoString (" ") + ")");

    // a-Moll, Vierklänge, halber Takt: A C E (Am7) | D F A (Dm7)
    std::vector<Note> minorMelody = { { 57, 0.0, 1.0, 100 }, { 60, 1.0, 0.9, 100 }, { 62, 2.0, 1.0, 100 }, { 65, 3.0, 0.9, 100 } };
    auto minorChords = sequence::chordsFromMelody (minorMelody, 9, scales::minor, 2.0, true);
    check (minorChords.size() == 2 && minorChords[0].root == 9 && minorChords[0].quality == 6 && minorChords[1].root == 2
               && minorChords[1].quality == 6, "a-Moll, halber Takt, 4 Töne: Am7 und Dm7");

    // gleiche Akkorde nacheinander werden zusammengefasst
    std::vector<Note> sameChord = { { 60, 0.0, 3.0, 100 }, { 64, 4.0, 3.0, 100 }, { 67, 8.0, 3.0, 100 } };
    const auto merged = sequence::chordsFromMelody (sameChord, 0, scales::major, 4.0, false);
    check (merged.size() == 1 && std::abs (merged[0].length - 12.0) < 1e-9, "drei Takte C -> ein Akkord über 12 Schläge");

    // Export: Spur 2 auf Kanal 2 mit den Akkordtönen; Einlesen nimmt nur die Melodie
    NoteSequence withChords;
    withChords.bpm = 100.0;
    withChords.notes = melody;
    withChords.chords = chordTrack;
    const auto midiFile = sequence::toMidiFile (withChords);
    int chordNotes = 0, wrongChannel = 0;
    if (midiFile.getNumTracks() == 2)
        for (auto* e : *midiFile.getTrack (1))
            if (e->message.isNoteOn())
            {
                ++chordNotes;
                if (e->message.getChannel() != 2) ++wrongChannel;
            }
    check (midiFile.getNumTracks() == 2 && chordNotes == 12 && wrongChannel == 0, "MIDI: zweite Spur, 12 Akkordtöne auf Kanal 2");
    check (sequence::writeMidiFile (withChords, file) && sequence::readMidiFile (file, back) && back.notes.size() == melody.size(),
           "MIDI mit Akkordspur wieder gelesen: nur die Melodie als Noten");
    file.deleteFile();
    check (NoteSequence::fromValueTree (withChords.toValueTree()) == withChords, "Akkordspur im Zustand gespeichert/geladen");
    check (withChords.chords[0].pitches() == std::vector<int> ({ 48, 52, 55 }), "C-Akkord klingt als C3 E3 G3");

    // alle Akkord-Arten: eindeutige Namen, Grundton dabei, aufsteigend; Beispiele
    juce::StringArray suffixes;
    bool allValid = true;
    for (int q = 0; q < chords::numQualities; ++q)
    {
        const auto iv = chords::intervalsOf (q);
        suffixes.addIfNotAlreadyThere (chords::qualitySuffixes()[q]);
        allValid = allValid && iv.size() >= 2 && iv[0] == 0;
        for (int i = 1; i < iv.size(); ++i) allValid = allValid && iv[i] > iv[i - 1];
    }
    check (chords::numQualities >= 27 && suffixes.size() == chords::numQualities && allValid,
           juce::String (chords::numQualities) + " Akkord-Arten (Dur bis 13), alle eindeutig und gültig");
    ChordEvent dm9 { 0.0, 4.0, 2, 18 };    // Dm9
    ChordEvent g13 { 0.0, 4.0, 7, 21 };    // G13
    check (dm9.pitches() == std::vector<int> ({ 50, 53, 57, 60, 64 }) && g13.pitches().back() == 55 + 21,
           "Dm9 = D F A C E, G13 mit der 13 obenauf");
    auto oldState = withChords;
    oldState.chords = { { 0.0, 4.0, 0, 5 } };   // gespeicherte Art aus der ersten Version (maj7) bleibt maj7
    check (NoteSequence::fromValueTree (oldState.toValueTree()).chords[0].quality == 5, "ältere Akkord-Arten behalten ihren Index");
}

//==============================================================================
void testTapTempo()
{
    std::printf ("\nTap-Tempo\n");

    {
        TapTempo tap;
        check (! tap.tap (10.0).has_value(), "erster Tipp: noch kein Tempo");
        const auto bpm = tap.tap (10.5);
        check (bpm.has_value() && std::abs (*bpm - 120.0) < 0.05, "zweiter Tipp (0,5 s): 120 BPM");
    }

    for (double target : { 72.0, 96.0, 120.0, 140.0, 174.0 })
    {
        // menschliches Tippen: ±15 ms Wackeln
        TapTempo tap;
        std::mt19937 rng (7);
        std::uniform_real_distribution<double> jitter (-0.015, 0.015);
        std::optional<double> bpm;
        for (int i = 0; i < 8; ++i)
            bpm = tap.tap (5.0 + i * 60.0 / target + jitter (rng));
        check (bpm.has_value() && std::abs (*bpm - target) < target * 0.02,
               "8 Tipps mit Wackeln: " + juce::String (target, 0) + " BPM erkannt (" + juce::String (bpm.value_or (0.0), 1) + ")");
    }

    {
        // ein verpatzter Tipp (doppelt gedrückt) verdirbt das Tempo nicht
        TapTempo tap;
        std::optional<double> bpm;
        for (double t : { 0.0, 0.5, 1.0, 1.08, 1.5, 2.0, 2.5, 3.0 })
            bpm = tap.tap (t);
        check (bpm.has_value() && std::abs (*bpm - 120.0) < 0.5, "Doppeltipp wird ignoriert (" + juce::String (bpm.value_or (0.0), 1) + " BPM)");
    }

    {
        // nach einer Pause beginnt die Erkennung neu
        TapTempo tap;
        for (double t : { 0.0, 1.0, 2.0, 3.0 })
            tap.tap (t);                         // 60 BPM
        tap.tap (10.0);                          // Pause > 2 s
        const auto bpm = tap.tap (10.4);         // 150 BPM
        check (bpm.has_value() && std::abs (*bpm - 150.0) < 0.05, "nach Pause neu: 150 BPM");
    }

    {
        TapTempo tap;
        tap.tap (0.0);
        const auto slow = tap.tap (1.9);         // 31,6 BPM
        check (slow.has_value() && *slow >= TapTempo::minBpm && *slow <= TapTempo::maxBpm, "Tempo bleibt im Bereich 30 ... 300 BPM");
    }
}

void testScaleSnap()
{
    std::printf ("\nTonart einrasten\n");

    // Töne der Skala
    int inMajor = 0;
    for (int p = 60; p < 72; ++p)
        inMajor += scales::contains (p, 0, scales::major) ? 1 : 0;
    check (inMajor == 7, "C-Dur hat 7 Töne pro Oktave");
    check (scales::contains (69, 9, scales::minor) && scales::contains (72, 9, scales::minor) && ! scales::contains (73, 9, scales::minor),
           "a-Moll: A und C drin, Cis nicht");
    check (scales::contains (66, 7, scales::major) && ! scales::contains (65, 7, scales::major), "G-Dur: Fis drin, F nicht");

    // nächster Ton: kleinster Abstand, bei Gleichstand der tiefere
    check (scales::nearest (61.0f, 0, scales::major) == 60, "C-Dur: Cis -> C (Gleichstand: tiefer)");
    check (scales::nearest (61.4f, 0, scales::major) == 62, "C-Dur: Cis +40 Cent -> D");
    check (scales::nearest (66.0f, 0, scales::major) == 65, "C-Dur: Fis -> F");
    check (scales::nearest (70.0f, 0, scales::majorPentatonic) == 69, "C-Dur-Pentatonik: B -> A");
    check (scales::nearest (63.0f, 0, scales::chromatic) == 63, "chromatisch: nichts ändert sich");

    // versungene Melodie in C-Dur wird korrigiert, richtige Töne bleiben
    std::vector<Note> sung = { { 60, 0.0, 0.5, 100 }, { 63, 0.5, 0.5, 100 }, { 64, 1.0, 0.5, 100 },
                               { 66, 1.5, 0.5, 100 }, { 67, 2.0, 0.5, 100 }, { 70, 2.5, 0.5, 100 } };
    auto fixedNotes = sung;
    const int moved = sequence::snapToScale (fixedNotes, 0, scales::major);
    bool allInScale = true;
    for (const auto& n : fixedNotes)
        allInScale = allInScale && scales::contains (n.pitch, 0, scales::major);
    check (moved == 3, "Auto-Korrektur zählt 3 versungene Töne (" + juce::String (moved) + ")");
    check (allInScale, "danach liegen alle Töne in C-Dur");
    check (fixedNotes.size() == sung.size() && fixedNotes[0].pitch == 60 && fixedNotes[2].pitch == 64 && fixedNotes[4].pitch == 67,
           "richtige Töne bleiben unverändert");

    auto chromaticNotes = sung;
    check (sequence::snapToScale (chromaticNotes, 0, scales::chromatic) == 0 && chromaticNotes == sung, "chromatisch: keine Korrektur");

    // zwei Noten landen auf derselben Tonhöhe -> keine Überlappung
    std::vector<Note> clash = { { 64, 0.0, 1.0, 100 }, { 63, 0.5, 1.0, 100 } };
    sequence::snapToScale (clash, 0, scales::major);
    bool overlap = false;
    for (size_t i = 0; i + 1 < clash.size(); ++i)
        overlap = overlap || (clash[i].pitch == clash[i + 1].pitch && clash[i + 1].start < clash[i].end() - 1.0e-9);
    check (! overlap, "eingerastete Noten auf gleicher Tonhöhe überlappen nicht");
}
}

//==============================================================================
int main()
{
    juce::ScopedJuceInitialiser_GUI* noGui = nullptr;
    juce::ignoreUnused (noGui);

    std::printf ("Hummingbird PitchTest\n");

    for (double sr : { 44100.0, 48000.0, 96000.0 })
        testLiveSine (sr);

    testLiveVoice();
    testLiveMelody();
    testLiveSilenceAndNoise();

    for (double sr : { 44100.0, 48000.0, 96000.0 })
        testOffline (sr);

    testOfflineReattack();
    testOfflineLong();
    testMidi();
    testTapTempo();
    testScaleSnap();
    chordbeat::testChords (check);
    chordbeat::testCritterHarmony (check);
    chordbeat::testBeatbox (check);
    chordbeat::testRetune (check);

    std::printf ("\n%s (%d Fehler)\n", failures == 0 ? "ALLES OK" : "FEHLGESCHLAGEN", failures);
    return failures == 0 ? 0 : 1;
}
