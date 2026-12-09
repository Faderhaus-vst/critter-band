#pragma once

/*
    Teil von PitchTest (braucht check() aus PitchTest.cpp):

      9.  Akkorde: Stufenakkorde in C-Dur / a-Moll, feste Typen, Lagen, Bass, Namen; ChordEngine aus Melodie-MIDI
      10. Beatbox: erzeugte Kick/Snare/Hi-Hat-Laute in Mustern -> richtige Drum-Noten, Latenz, kein Auslösen bei
          Stille, Rauschen oder einem gehaltenen Ton; Einlernen mit vertauschten Lauten
      11. Retune Speed: 0 ms = harte Noten ohne Pitch-Bend; 120 ms = Bend startet beim gesungenen Ton und erreicht
          die Zielnote; ohne Tonart (chromatisch) bleibt der Pitch-Bend-Schalter zuständig
*/

#include "../Source/Dsp/ChordEngine.h"
#include "../Source/Dsp/BeatboxDetector.h"
#include "../Source/Dsp/LiveNoteEngine.h"
#include "../Source/Dsp/Harmony.h"
#include "../Source/Model/NoteSequence.h"
#include "CritterJsReference.h"

namespace chordbeat
{
using namespace hb;

/** Einfacher RBJ-Filter für die erzeugten Laute. */
struct BeatboxTestFilter
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set (double sr, double f, bool high)
    {
        const double w = juce::MathConstants<double>::twoPi * f / sr, cs = std::cos (w), alpha = std::sin (w) / (2.0 * 0.707);
        const double a0 = 1.0 + alpha;
        b0 = (high ? (1.0 + cs) : (1.0 - cs)) * 0.5 / a0;
        b1 = (high ? -(1.0 + cs) : (1.0 - cs)) / a0;
        b2 = b0;
        a1 = -2.0 * cs / a0;
        a2 = (1.0 - alpha) / a0;
    }
    void highPass (double sr, double f) { set (sr, f, true); }
    void lowPass (double sr, double f)  { set (sr, f, false); }
    float run (float x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
};

inline std::vector<int> sorted (std::vector<int> v) { std::sort (v.begin(), v.end()); return v; }

inline std::vector<int> notesOf (const chords::Chord& c)
{
    return std::vector<int> (c.notes.begin(), c.notes.begin() + c.count);
}

inline juce::String list (const std::vector<int>& v)
{
    juce::StringArray s;
    for (int n : v) s.add (juce::String (n));
    return s.joinIntoString (" ");
}

inline void testChords (void (*check) (bool, const juce::String&))
{
    std::printf ("\nAkkorde\n");

    chords::Settings s;
    s.root = 0; s.scale = scales::major; s.voicing = chords::close;

    // C-Dur, Dreiklänge auf jeder Stufe (eng, eine Oktave unter dem gesungenen Ton)
    struct Case { int sung; const char* name; std::vector<int> notes; };
    const Case triads[] = { { 60, "C",    { 48, 52, 55 } }, { 62, "Dm",   { 50, 53, 57 } }, { 64, "Em",   { 52, 55, 59 } },
                            { 65, "F",    { 53, 57, 60 } }, { 67, "G",    { 55, 59, 62 } }, { 69, "Am",   { 57, 60, 64 } },
                            { 71, "Bdim", { 59, 62, 65 } } };
    bool allTriads = true;
    for (const auto& c : triads)
    {
        const auto chord = chords::build (c.sung, s);
        const bool ok = notesOf (chord) == c.notes && chords::name (chord) == c.name;
        if (! ok)
            std::printf ("    %d -> %s [%s]\n", c.sung, chords::name (chord).toRawUTF8(), list (notesOf (chord)).toRawUTF8());
        allTriads = allTriads && ok;
    }
    check (allTriads, "C-Dur: Stufenakkorde C Dm Em F G Am Bdim");

    s.type = chords::diatonicSeventh;
    const auto g7 = chords::build (67, s), cmaj7 = chords::build (72, s), bm7b5 = chords::build (71, s);
    check (chords::name (g7) == "G7" && notesOf (g7) == std::vector<int> { 55, 59, 62, 65 }, "Vierklang auf der 5. Stufe = G7");
    check (chords::name (cmaj7) == "Cmaj7" && chords::name (bm7b5) == "Bm7b5", "Vierklänge Cmaj7 und Bm7b5");

    // a-Moll (natürlich): a = Am, c = C, e = Em; deutsch heißt B "H"
    chords::Settings minor; minor.root = 9; minor.scale = scales::minor; minor.voicing = chords::close;
    check (chords::name (chords::build (57, minor)) == "Am" && chords::name (chords::build (60, minor)) == "C"
           && chords::name (chords::build (64, minor)) == "Em", "a-Moll: Am, C, Em");
    check (chords::name (chords::build (71, minor), true) == "Hdim", "deutscher Name Hdim");

    // nicht in der Tonart (C# in C-Dur) -> nächste Stufe; Pentatonik nutzt ihr Dur
    check (chords::name (chords::build (61, s)) == "Cmaj7", "Ton außerhalb der Tonart rückt auf die nächste Stufe");
    chords::Settings penta = s; penta.type = chords::diatonicTriad; penta.scale = scales::majorPentatonic;
    check (chords::name (chords::build (69, penta)) == "Am", "Dur-Pentatonik: Stufen wie Dur");

    // feste Typen
    chords::Settings fixedType; fixedType.voicing = chords::close;
    const std::pair<int, const char*> fixedCases[] = { { chords::major, "D" }, { chords::minor, "Dm" }, { chords::dominant7, "D7" },
                                                       { chords::major7, "Dmaj7" }, { chords::minor7, "Dm7" },
                                                       { chords::sus2, "Dsus2" }, { chords::sus4, "Dsus4" }, { chords::power, "D5" } };
    bool fixedOk = true;
    for (auto [type, expected] : fixedCases)
    {
        fixedType.type = type;
        fixedOk = fixedOk && chords::name (chords::build (62, fixedType)) == expected;
    }
    check (fixedOk, "feste Typen D D m 7 maj7 m7 sus2 sus4 5");

    // Lagen: Melodie oben (alle Töne unter dem gesungenen), weit, Bass, Oktave
    chords::Settings top = s; top.type = chords::diatonicTriad; top.voicing = chords::melodyOnTop;
    const auto onTop = notesOf (chords::build (64, top));   // E in C-Dur = Em -> G und H unter E
    check (onTop == std::vector<int> { 55, 59 }, "Melodie oben: Em unter E4 = G3 B3 [" + list (onTop) + "]");
    chords::Settings wide = top; wide.voicing = chords::open;
    check (notesOf (chords::build (60, wide)) == std::vector<int> { 48, 55, 64 }, "weit: C3 G3 E4");
    chords::Settings bass = s; bass.type = chords::diatonicTriad; bass.bass = true; bass.octave = 1;
    check (notesOf (chords::build (60, bass)) == std::vector<int> { 48, 60, 64, 67 }, "Bass + Oktave hoch: C3 + C4 E4 G4");

    // ChordEngine: Melodie (Kanal 1) + Akkorde (Kanal 2), sauberes Loslassen
    ChordEngine engine;
    ChordEngineSettings es;
    es.chords = true; es.melody = true; es.melodyChannel = 1; es.chordChannel = 2;
    es.chord = s; es.chord.type = chords::diatonicTriad;
    engine.setSettings (es);

    juce::MidiBuffer in, out;
    in.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 10);
    in.addEvent (juce::MidiMessage::noteOff (1, 67), 200);
    in.addEvent (juce::MidiMessage::noteOn (1, 69, (juce::uint8) 90), 210);
    engine.process (in, out);

    std::vector<int> ch1On, ch2On, ch2Off;
    for (const auto m : out)
    {
        const auto msg = m.getMessage();
        if (msg.isNoteOn() && msg.getChannel() == 1) ch1On.push_back (msg.getNoteNumber());
        if (msg.isNoteOn() && msg.getChannel() == 2) ch2On.push_back (msg.getNoteNumber());
        if (msg.isNoteOff() && msg.getChannel() == 2) ch2Off.push_back (msg.getNoteNumber());
    }
    check (ch1On == std::vector<int> { 67, 69 }, "Melodie auf Kanal 1");
    check (sorted (ch2On) == sorted ({ 55, 59, 62, 57, 60, 64 }), "Akkorde G und Am auf Kanal 2 [" + list (ch2On) + "]");
    check (sorted (ch2Off) == sorted ({ 55, 59, 62 }), "G wird beim Loslassen beendet");
    check (engine.displayRoot == 69 && engine.displayQuality == 1, "Anzeige: Am");

    juce::MidiBuffer rel;
    engine.releaseAll (rel, 0);
    int offs = 0;
    for (const auto m : rel) if (m.getMessage().isNoteOff()) ++offs;
    check (offs == 4, "Alles aus: Melodie + 3 Akkordtöne");

    // nur Akkorde, ohne Melodie: der gesungene Ton liegt (Melodie oben) im Akkord
    es.melody = false; es.chord.voicing = chords::melodyOnTop;
    ChordEngine onlyChords;
    onlyChords.setSettings (es);
    juce::MidiBuffer in2, out2;
    in2.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
    onlyChords.process (in2, out2);
    std::vector<int> notes2; bool anyCh1 = false;
    for (const auto m : out2)
    {
        if (m.getMessage().isNoteOn()) notes2.push_back (m.getMessage().getNoteNumber());
        anyCh1 = anyCh1 || m.getMessage().getChannel() == 1;
    }
    check (! anyCh1 && sorted (notes2) == std::vector<int> { 52, 55, 60 }, "nur Akkorde: C-Dur mit C oben, keine Melodie [" + list (sorted (notes2)) + "]");
}

//==============================================================================
/** Critter Band (HANDOFF §7, §12): Stufenakkorde, Akkord pro gesungener Note, Voicing unter der Melodie.
    Geprüft gegen die JS-Logik des Entwurfs (Tests/CritterJsReference.h, erzeugt aus Bee.dc.html). */
inline void testCritterHarmony (void (*check) (bool, const juce::String&))
{
    std::printf ("\nCritter Band: Akkorde wie im Entwurf\n");

    // Abnahme §12: C-Dur, gesungene A5 (MIDI 69)
    {
        const auto [r3, t3] = harmony::chordForMelody (69, 0, scales::major, false);
        int tones[4] = {};
        const int n3 = harmony::voiceUnder (r3, t3, 69, 3, tones);
        check (r3 == 9 && t3 == 1 && n3 == 2 && tones[0] == 64 - 4 && tones[1] == 64,
               "C-Dur, 3 Töne: A5 -> Am mit E5 und C5 darunter [" + juce::String (tones[0]) + " " + juce::String (tones[1]) + "]");

        const auto [r4, t4] = harmony::chordForMelody (69, 0, scales::major, true);
        const int n4 = harmony::voiceUnder (r4, t4, 69, 4, tones);
        std::vector<int> v (tones, tones + n4);
        std::sort (v.begin(), v.end());
        check (r4 == 9 && t4 == 6 && v == std::vector<int> { 60, 64, 67 }, "C-Dur, 4 Töne: A5 -> Am7 mit C5, E5, G5 darunter [" + list (v) + "]");

        // dieselbe Rechnung über die Akkordspur (ein Akkord pro Note, gleicher Start, gleiche Länge)
        std::vector<Note> melody { { 69, 2.0, 1.5, 100 }, { 67, 3.5, 0.5, 90 } };
        const auto chords3 = sequence::chordsPerNote (melody, 0, scales::major, false);
        const auto chords4 = sequence::chordsPerNote (melody, 0, scales::major, true);
        check (chords3.size() == 2 && chords3[0].start == 2.0 && chords3[0].length == 1.5 && chords3[0].root == 9
               && chords3[0].quality == 1 && chords3[0].pitches() == std::vector<int> { 60, 64 }
               && chords3[1].root == 7 && chords3[1].quality == 0,
               "Akkordspur: ein Akkord pro Note (Am über A5, G über G5), Töne C5 E5");
        check (chords4[0].quality == 6 && chords4[0].pitches() == std::vector<int> { 60, 64, 67 } && chords4[1].quality == 4,
               "Akkordspur mit 4 Tönen: Am7 (C5 E5 G5), G7");

        ChordEvent empty = chords3[0];
        empty.root = -1;
        check (empty.isEmpty() && empty.pitches().empty(), "gelöschter Akkord: Slot bleibt, klingt nicht");
    }

    // Stufenakkorde und Bezeichnungen
    {
        const auto c = harmony::degreeChords (0, scales::major);
        const char* expect[] = { "I", "ii", "iii", "IV", "V", "vi", "vii\xc2\xb0" };
        bool ok = true;
        for (int i = 0; i < 7; ++i)
            ok = ok && harmony::degreeLabel (i, c[(size_t) i].triad) == juce::String::fromUTF8 (expect[i]);
        check (ok && c[6].triad == 2 && c[6].seventh == 7 && c[4].seventh == 4, "C-Dur: I ii iii IV V vi vii°, G7, Hm7b5");
        const auto hm = harmony::degreeChords (9, scales::harmonicMinor);
        check (hm[2].triad == 3 && harmony::degreeLabel (2, hm[2].triad) == "III+", "a-Moll harmonisch: III+ (übermäßig)");
        check (harmony::fitsKey (9, 1, 0, scales::major) && ! harmony::fitsKey (9, 0, 0, scales::major), "passt zur Tonart: Am ja, A-Dur nein");
        check (scales::snap (61, 0, scales::major) == 60 && scales::snap (66, 0, scales::major) == 65, "Einrasten: Gleichstand -> tieferer Ton");
    }

    // ganze Tabelle aus dem Entwurf: alle Grundtöne, alle 10 Tonleitern, 3 und 4 Töne, Melodie G4..A6
    int mismatches = 0, total = 0;
    for (const auto& row : critterjs::rows)
    {
        ++total;
        const int melody = scales::snap (row.sung, row.root, row.scale);
        const auto [r, t] = harmony::chordForMelody (melody, row.root, row.scale, row.four != 0);
        int tones[4] = { -1, -1, -1, -1 };
        harmony::voiceUnder (r, t, melody, row.four ? 4 : 3, tones);
        bool same = melody == row.melody && r == row.chordRoot && t == row.type;
        for (int i = 0; i < 3; ++i)
            same = same && tones[i] == row.tones[i];
        if (! same && ++mismatches <= 5)
            std::printf ("    Abweichung: Grundton %d Tonleiter %d %s Note %d -> Melodie %d Akkord %d/%d [%d %d %d], Entwurf %d %d/%d [%d %d %d]\n",
                         row.root, row.scale, row.four ? "4" : "3", row.sung, melody, r, t, tones[0], tones[1], tones[2],
                         row.melody, row.chordRoot, row.type, row.tones[0], row.tones[1], row.tones[2]);
    }
    check (mismatches == 0, "gleich wie die JS-Logik des Entwurfs: " + juce::String (total - mismatches) + "/" + juce::String (total) + " Fälle");

    // live: dieselbe Logik pro erkannter Note (Melodie oben, 3 und 4 Töne)
    {
        chords::Settings s;
        s.root = 0; s.scale = scales::major; s.voicing = chords::melodyOnTop; s.type = chords::diatonicTriad;
        const auto am = chords::build (69, s);
        s.type = chords::diatonicSeventh;
        const auto am7 = chords::build (69, s);
        check (notesOf (am) == std::vector<int> { 60, 64 } && notesOf (am7) == std::vector<int> { 60, 64, 67 } && am7.quality == 6,
               "live: A5 -> Am (C5 E5) bzw. Am7 (C5 E5 G5) unter der Melodie");
    }

    // Palette (Bee · Live): ein gewählter Akkord klingt sofort und überschreibt die Akkorde zur Melodie
    {
        ChordEngine engine;
        ChordEngineSettings es;
        es.chords = true; es.melody = true; es.melodyChannel = 1; es.chordChannel = 2;
        es.chord.root = 0; es.chord.scale = scales::major; es.chord.voicing = chords::melodyOnTop;
        engine.setSettings (es);
        engine.setPaletteChord (5, 0);   // F-Dur
        juce::MidiBuffer out;
        engine.processPalette (out);
        juce::MidiBuffer in;
        in.addEvent (juce::MidiMessage::noteOn (1, 69, (juce::uint8) 100), 10);
        engine.process (in, out);
        std::vector<int> ch2;
        for (const auto m : out)
            if (m.getMessage().isNoteOn() && m.getMessage().getChannel() == 2)
                ch2.push_back (m.getMessage().getNoteNumber());
        check (sorted (ch2) == std::vector<int> { 65, 69, 72 }, "Palette F: F5 A5 C6, gesungene Note ändert den Akkord nicht [" + list (ch2) + "]");
        engine.setPaletteChord (-1, 0);
        juce::MidiBuffer off;
        engine.processPalette (off);
        int offs = 0;
        for (const auto m : off) if (m.getMessage().isNoteOff()) ++offs;
        check (offs == 3, "Palette loslassen beendet den Akkord");
    }
}

//==============================================================================
// Erzeugte Beatbox-Laute (grob wie gesprochene Laute ins Mikrofon)
inline void addKick (std::vector<float>& a, double sr, double start, float db, std::mt19937& rng)
{
    std::normal_distribution<float> g (0.0f, 1.0f);
    const float amp = std::pow (10.0f, db / 20.0f);
    double phase = 0.0;
    for (int i = 0; i < (int) (0.16 * sr); ++i)
    {
        const double t = i / sr;
        const double f = 55.0 + 95.0 * std::exp (-t / 0.03);          // "b"-Lippenstoß: 150 -> 55 Hz
        phase += juce::MathConstants<double>::twoPi * f / sr;
        const float env = (float) (std::min (1.0, t / 0.002) * std::exp (-t / 0.05));
        const float click = t < 0.004 ? 0.15f * g (rng) : 0.0f;
        const auto idx = (size_t) (start * sr) + (size_t) i;
        if (idx < a.size()) a[idx] += amp * (env * (float) std::sin (phase) + click);
    }
}

inline void addSnare (std::vector<float>& a, double sr, double start, float db, std::mt19937& rng)
{
    std::normal_distribution<float> g (0.0f, 1.0f);
    const float amp = std::pow (10.0f, db / 20.0f);
    BeatboxTestFilter bp1, bp2;
    bp1.highPass (sr, 900.0); bp2.lowPass (sr, 4000.0);
    for (int i = 0; i < (int) (0.14 * sr); ++i)
    {
        const double t = i / sr;
        const float env = (float) (std::min (1.0, t / 0.001) * std::exp (-t / 0.045));
        const float noise = bp2.run (bp1.run (g (rng))) * 1.6f;
        const float body = 0.35f * (float) std::sin (juce::MathConstants<double>::twoPi * 190.0 * t) * (float) std::exp (-t / 0.02);
        const auto idx = (size_t) (start * sr) + (size_t) i;
        if (idx < a.size()) a[idx] += amp * env * (noise + body);
    }
}

inline void addHat (std::vector<float>& a, double sr, double start, float db, std::mt19937& rng)
{
    std::normal_distribution<float> g (0.0f, 1.0f);
    const float amp = std::pow (10.0f, db / 20.0f);
    BeatboxTestFilter hp1, hp2;
    hp1.highPass (sr, 6500.0); hp2.highPass (sr, 6500.0);
    for (int i = 0; i < (int) (0.06 * sr); ++i)
    {
        const double t = i / sr;
        const float env = (float) (std::min (1.0, t / 0.001) * std::exp (-t / 0.018));
        const auto idx = (size_t) (start * sr) + (size_t) i;
        if (idx < a.size()) a[idx] += amp * env * hp2.run (hp1.run (g (rng))) * 2.0f;
    }
}

struct Hit { int sample; int note; int velocity; };

inline std::vector<Hit> runBeatbox (BeatboxDetector& d, const std::vector<float>& audio, int block = 256)
{
    std::vector<Hit> hits;
    juce::MidiBuffer midi;
    for (int pos = 0; pos < (int) audio.size(); pos += block)
    {
        const int n = std::min (block, (int) audio.size() - pos);
        midi.clear();
        d.process (audio.data() + pos, n, midi);
        for (const auto m : midi)
            if (m.getMessage().isNoteOn())
                hits.push_back ({ pos + m.samplePosition, m.getMessage().getNoteNumber(), m.getMessage().getVelocity() });
    }
    return hits;
}

inline void testBeatbox (void (*check) (bool, const juce::String&))
{
    std::printf ("\nBeatbox\n");

    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::mt19937 rng (7);
        // Muster (8 Schläge bei 120 BPM, Achtel): K H S H K K S H, verschiedene Lautstärken
        const int pattern[] = { 0, 2, 1, 2, 0, 0, 1, 2, 0, 2, 1, 2, 0, 0, 1, 2 };
        const float levels[] = { -12, -18, -14, -24, -10, -20, -16, -22, -12, -18, -14, -24, -10, -20, -16, -22 };
        std::vector<float> audio ((size_t) (4.5 * sr), 0.0f);
        std::vector<double> starts;
        for (int i = 0; i < 16; ++i)
        {
            const double t = 0.25 + i * 0.25;
            starts.push_back (t);
            if (pattern[i] == 0) addKick (audio, sr, t, levels[i], rng);
            if (pattern[i] == 1) addSnare (audio, sr, t, levels[i], rng);
            if (pattern[i] == 2) addHat (audio, sr, t, levels[i], rng);
        }
        std::normal_distribution<float> g (0.0f, 1.0f);
        for (auto& v : audio) v += 0.0005f * g (rng);   // Raumrauschen -66 dB

        BeatboxDetector d;
        d.prepare (sr);
        BeatboxSettings bs; bs.gateDb = -45.0f;
        d.setSettings (bs);
        const auto hits = runBeatbox (d, audio);

        const int notes[] = { 36, 38, 42 };
        int correct = 0;
        double worstLatency = 0.0;
        for (size_t i = 0; i < starts.size() && i < hits.size(); ++i)
        {
            if (hits[i].note == notes[pattern[i]]) ++correct;
            worstLatency = std::max (worstLatency, (hits[i].sample / sr - starts[i]) * 1000.0);
        }
        const juce::String srText = juce::String ((int) sr) + " Hz: ";
        check (hits.size() == 16, srText + "16 Treffer erkannt (" + juce::String ((int) hits.size()) + ")");
        check (correct == 16, srText + "alle Laute richtig eingeordnet (" + juce::String (correct) + "/16)");
        check (worstLatency < 20.0, srText + "Note-On spätestens 20 ms nach dem Laut (" + juce::String (worstLatency, 1) + " ms)");

        if (sr == 48000.0)
        {
            const bool louder = hits.size() == 16 && hits[4].velocity > hits[5].velocity;   // -10 dB gegen -20 dB
            check (louder, "lauter Laut = stärkerer Anschlag");
        }
    }

    // Stille, Rauschen und ein gehaltener gesungener Ton lösen nichts (bzw. höchstens einmal am Einsatz) aus
    {
        const double sr = 48000.0;
        std::mt19937 rng (3);
        std::normal_distribution<float> g (0.0f, 1.0f);
        std::vector<float> quiet ((size_t) (3 * sr));
        for (auto& v : quiet) v = 0.002f * g (rng);   // -54 dB Rauschen, unter dem Gate
        BeatboxDetector d; d.prepare (sr); d.setSettings ({});
        check (runBeatbox (d, quiet).empty(), "leises Rauschen: keine Treffer");

        auto tone = testsignals::render ({ { 57.0f, 0.2, 2.5, 40.0f } }, sr, 3.0, false);
        BeatboxDetector d2; d2.prepare (sr); d2.setSettings ({});
        check (runBeatbox (d2, tone).size() <= 1, "gehaltener Ton mit Vibrato: höchstens ein Treffer am Einsatz");
    }

    // Einlernen: Nutzer macht "Kick" wie unsere Snare und umgekehrt -> nach dem Einlernen stimmt es trotzdem
    {
        const double sr = 48000.0;
        std::mt19937 rng (11);
        BeatboxDetector d; d.prepare (sr); d.setSettings ({});

        const auto learn = [&] (int sound, void (*gen) (std::vector<float>&, double, double, float, std::mt19937&))
        {
            std::vector<float> a ((size_t) (1.6 * sr), 0.0f);
            for (int i = 0; i < 4; ++i) gen (a, sr, 0.1 + i * 0.35, -14.0f - 2.0f * (float) i, rng);
            d.setLearning (sound);
            runBeatbox (d, a);
        };
        learn (beatbox::kick, addSnare);
        learn (beatbox::snare, addKick);
        learn (beatbox::hihat, addHat);
        d.setLearning (-1);
        check (d.getProfile().isComplete() && d.learnedHits == 12, "Einlernen: 3 Laute mit je 4 Beispielen");

        std::vector<float> test ((size_t) (2.0 * sr), 0.0f);
        addKick (test, sr, 0.2, -12.0f, rng);    // jetzt "Snare"
        addSnare (test, sr, 0.7, -12.0f, rng);   // jetzt "Kick"
        addHat (test, sr, 1.2, -16.0f, rng);
        const auto hits = runBeatbox (d, test);
        check (hits.size() == 3 && hits[0].note == 38 && hits[1].note == 36 && hits[2].note == 42, "nach dem Einlernen: eigene Laute richtig");

        const auto restored = beatbox::Profile::fromString (d.getProfile().toString());
        check (restored.isComplete() && std::abs (restored.centre[1][0] - d.getProfile().centre[1][0]) < 1.0e-3f,
               "Profil als Text speichern und laden");
    }
}

//==============================================================================
struct BendTrace { std::vector<std::pair<double, float>> bends; std::vector<int> notes; };   // Zeit (s), Halbtöne

inline BendTrace runLive (const LiveSettings& settings, const std::vector<float>& audio, double sr)
{
    LiveNoteEngine engine;
    engine.prepare (sr, settings);
    BendTrace t;
    juce::MidiBuffer midi;
    for (int pos = 0; pos < (int) audio.size(); pos += 256)
    {
        const int n = std::min (256, (int) audio.size() - pos);
        midi.clear();
        engine.process (audio.data() + pos, n, midi);
        for (const auto m : midi)
        {
            const auto msg = m.getMessage();
            if (msg.isPitchWheel())
                t.bends.push_back ({ (pos + m.samplePosition) / sr, (msg.getPitchWheelValue() - 8192) / 8191.0f * 2.0f });
            if (msg.isNoteOn())
                t.notes.push_back (msg.getNoteNumber());
        }
    }
    return t;
}

inline void testRetune (void (*check) (bool, const juce::String&))
{
    std::printf ("\nRetune Speed\n");
    const double sr = 48000.0;
    // gesungen 30 Cent über A3 (57.3), Tonart C-Dur: Zielnote A3 (57)
    const auto audio = testsignals::render ({ { 57.3f, 0.1, 1.2, 0.0f } }, sr, 1.5, true);

    LiveSettings s;
    s.root = 0; s.scale = scales::major; s.pitchBend = true;

    s.retuneMs = 0.0f;
    const auto hard = runLive (s, audio, sr);
    bool allCentre = true;
    for (auto& b : hard.bends) allCentre = allCentre && std::abs (b.second) < 0.01f;
    check (hard.notes == std::vector<int> { 57 } && allCentre, "Retune 0 ms: Note A3, kein Pitch-Bend (hart)");

    s.retuneMs = 120.0f;
    const auto soft = runLive (s, audio, sr);
    float first = 0.0f, late = 1.0f;
    double firstTime = -1.0;
    for (auto& b : soft.bends)
    {
        if (firstTime < 0.0 && std::abs (b.second) > 0.05f) { first = b.second; firstTime = b.first; }
        if (b.first > 0.7) late = std::abs (b.second);
    }
    check (first > 0.18f && first < 0.4f, "Retune 120 ms: Bend beginnt beim gesungenen Ton (+" + juce::String (first * 100.0f, 0) + " Cent)");
    check (late < 0.05f, "Retune 120 ms: nach 0,6 s auf der Zielnote (" + juce::String (late * 100.0f, 1) + " Cent übrig)");

    // ohne Tonart: Pitch-Bend-Schalter wie bisher (bleibt bei +30 Cent), Ton außerhalb C-Dur (C#) wird nicht gerückt
    LiveSettings free = s;
    free.scale = scales::chromatic;
    const auto raw = runLive (free, audio, sr);
    float rawLate = 0.0f;
    for (auto& b : raw.bends) if (b.first < 1.25) rawLate = b.second;   // zuletzt gesendeter Wert vor dem Ende des Tons
    check (rawLate > 0.2f, "Tonart aus: Pitch-Bend folgt der Stimme (+" + juce::String (rawLate * 100.0f, 0) + " Cent)");
    const auto sharp = testsignals::render ({ { 61.0f, 0.1, 0.6, 0.0f } }, sr, 0.9, true);
    check (runLive (free, sharp, sr).notes == std::vector<int> { 61 } && runLive (s, sharp, sr).notes != std::vector<int> { 61 },
           "Tonart aus: C# bleibt C#, Tonart an (C-Dur): C# wird gerückt");
}
}
