/*
    HostTest - prüft die Audio-Verarbeitung der App von außen (wie die App sie benutzt):

      1. Live: gesungene Melodie rein -> MIDI-Noten raus, eingebaute Flöte klingt (Mithören an), Latenz
      2. Aufnahme -> genaue Analyse -> Notenspur
      3. Vorhören der Notenspur über das Instrument
      4. Zustand speichern und in einer neuen Instanz laden
      5. App: Mithören aus = nur MIDI; Akkorde auf Kanal 2; Beatbox -> Drums auf Kanal 10; MIDI-Ausgang der App
         bekommt Live-Noten, aber kein Vorhören; Fenster mit drei Seiten
      6. optional: echtes VST3-Instrument laden, spielen, CPU-Last, Zustand mit Instrument

    Aufruf:  HummingbirdHostTest.exe [Instrument.vst3]
*/

#include <juce_audio_processors/juce_audio_processors.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/Ui/Critter.h"
#include "../Source/Model/MidiImport.h"
#include "../Source/Ui/Scenes/FlightScene.h"
#include "../Source/Ui/Scenes/SwarmScene.h"
#include "../Source/Ui/Scenes/PondScene.h"
#include "DesignSystem.h"
#include "TestSignals.h"
#include "ChordBeatTests.h"
#include <map>
#include <set>

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool); }   // Ereignisschleife von JUCE unter Linux
#endif

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

using namespace juce;
using namespace testsignals;

namespace
{
int failures = 0;

void check (bool ok, const String& what)
{
    std::printf ("  [%s] %s\n", ok ? " ok " : "FEHL", what.toRawUTF8());
    if (! ok) ++failures;
}

constexpr double sr = 48000.0;
constexpr int blockSize = 256;

void setParam (HummingbirdProcessor& p, const char* id, float value)
{
    auto* param = p.params.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

std::unique_ptr<HummingbirdProcessor> makeProcessor (bool monitor = true)
{
    std::unique_ptr<HummingbirdProcessor> p (dynamic_cast<HummingbirdProcessor*> (createPluginFilter()));
    p->setPlayConfigDetails (2, 2, sr, blockSize);
    p->prepareToPlay (sr, blockSize);
    setParam (*p, "monitor", monitor ? 1.0f : 0.0f);   // die Tests 1-4 hören das Instrument
    return p;
}

struct RunResult
{
    std::vector<std::pair<int, int>> noteOns;   // Sample, Note
    std::vector<float> output;                   // linker Kanal
    double cpuSeconds = 0.0;
};

RunResult run (HummingbirdProcessor& p, const std::vector<float>& mono)
{
    RunResult result;
    result.output.resize (mono.size());
    AudioBuffer<float> buffer (2, blockSize);
    MidiBuffer midi;

    for (int pos = 0; pos < (int) mono.size(); pos += blockSize)
    {
        const int n = jmin (blockSize, (int) mono.size() - pos);
        AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 2, n);
        for (int ch = 0; ch < 2; ++ch)
            view.copyFrom (ch, 0, mono.data() + pos, n);
        midi.clear();

        const auto t0 = Time::getHighResolutionTicks();
        p.processBlock (view, midi);
        result.cpuSeconds += Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);

        for (const auto m : midi)
            if (m.getMessage().isNoteOn())
                result.noteOns.push_back ({ pos + m.samplePosition, m.getMessage().getNoteNumber() });

        std::copy (view.getReadPointer (0), view.getReadPointer (0) + n, result.output.begin() + pos);
    }

    return result;
}

float rmsDb (const std::vector<float>& x, double from, double to)
{
    double sum = 0.0;
    int n = 0;
    for (int i = (int) (from * sr); i < (int) (to * sr) && i < (int) x.size(); ++i, ++n)
        sum += (double) x[(size_t) i] * x[(size_t) i];
    return n > 0 ? Decibels::gainToDecibels ((float) std::sqrt (sum / n), -140.0f) : -140.0f;
}

std::vector<SungNote> melody()
{
    std::vector<SungNote> m;
    double t = 0.3;
    for (int note : { 57, 60, 62, 64, 62, 60, 55, 57 })
    {
        m.push_back ({ (float) note, t, 0.4, 25.0f });
        t += 0.55;
    }
    return m;
}

/** Testspur mit Melodie, Akkorden und Drums auf die getrennten Spuren der Tiere verteilen. */
void setAllTracks (HummingbirdProcessor& p, const hb::NoteSequence& seq, bool followMelody = true)
{
    auto bird = seq;  bird.chords.clear();  bird.drums.clear();
    auto bee = seq;   bee.drums.clear();
    auto frog = seq;  frog.notes.clear();   frog.chords.clear();
    p.setSequence (bird, "test", false, 0);
    p.setSequence (bee, "test", followMelody, 1);
    p.setSequence (frog, "test", false, 2);
}

void pump (int ms)
{
    // Windows-Nachrichten abarbeiten (callAsync landet über das versteckte JUCE-Fenster)
    const auto end = Time::getMillisecondCounter() + (uint32) ms;
    while (Time::getMillisecondCounter() < end)
    {
       #ifdef _WIN32
        MSG msg;
        while (PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage (&msg);
            DispatchMessageW (&msg);
        }
       #else
        while (juce::detail::dispatchNextMessageOnSystemQueue (true)) {}
       #endif
        Thread::sleep (2);
    }
}

//==============================================================================
void testLive (HummingbirdProcessor& p, const String& what)
{
    const auto m = melody();
    const auto audio = render (m, sr, m.back().start + m.back().duration + 0.4, false, 0.0f, -60.0f, 3);
    const auto r = run (p, audio);

    bool same = r.noteOns.size() == m.size();
    for (size_t i = 0; same && i < m.size(); ++i)
        same = r.noteOns[i].second == (int) m[i].midi;

    // Latenz: Einsatz der Stimme -> Note-On, und -> Instrument hörbar (-50 dBFS)
    double midiLatency = 0.0, audioLatency = 0.0;
    if (! r.noteOns.empty())
    {
        midiLatency = (r.noteOns[0].first - m[0].start * sr) * 1000.0 / sr;
        for (int i = (int) (m[0].start * sr); i < (int) r.output.size(); ++i)
            if (std::abs (r.output[(size_t) i]) > 0.003f)
            {
                audioLatency = (i - m[0].start * sr) * 1000.0 / sr;
                break;
            }
    }

    const float level = rmsDb (r.output, m[0].start + 0.1, m[0].start + 0.35);
    const double realtime = r.cpuSeconds / ((double) audio.size() / sr) * 100.0;

    String got;
    for (const auto& n : r.noteOns) got << n.second << " ";
    std::printf ("  Noten: %s\n  MIDI-Latenz %.1f ms, hörbar nach %.1f ms, Pegel %.1f dBFS, CPU %.1f %% eines Kerns\n",
                 got.toRawUTF8(), midiLatency, audioLatency, level, realtime);

    check (same, what + ": Melodie richtig als MIDI ausgegeben");
    check (level > -45.0f, what + ": Instrument klingt");
    check (midiLatency < 35.0, what + ": Note-On nach weniger als 35 ms");
}

void testRecordAndAnalyse (HummingbirdProcessor& p)
{
    std::printf ("\nAufnahme -> Analyse\n");
    const auto m = melody();
    const auto audio = render (m, sr, m.back().start + m.back().duration + 0.4, false, -20.0f, -60.0f, 5);

    p.setCountIn (false);   // ohne Vorzähler: Aufnahme beginnt sofort
    p.startRecording();
    run (p, audio);
    p.stopRecording();

    for (int i = 0; i < 400 && p.isAnalysing(); ++i)
        pump (20);
    pump (50);

    const auto& seq = p.getSequence();
    bool same = seq.notes.size() == m.size();
    for (size_t i = 0; same && i < m.size(); ++i)
        same = seq.notes[i].pitch == (int) m[i].midi
               && std::abs (seq.notes[i].start * 60.0 / seq.bpm - m[i].start) < 0.05;

    std::printf ("  %s\n", p.getAnalysisInfo().toRawUTF8());
    check (! p.isAnalysing(), "Analyse fertig");
    check (same, "Notenspur stimmt mit der gesungenen Melodie (Ton + Einsatz ±50 ms)");
    check (p.getUndoManager().canUndo(), "Analyse ist rückgängig machbar");
}

/** Vorzähler: ein Takt Klicks, dann beginnt die Aufnahme taktgenau; Metronom klickt hörbar. */
void testCountInAndMetronome()
{
    std::printf ("\nVorzähler und Metronom\n");
    auto p = makeProcessor();
    p->params.getParameter ("live")->setValueNotifyingHost (0.0f);   // nur Klicks am Ausgang
    p->params.getParameter ("dry")->setValueNotifyingHost (0.0f);
    p->setUserBpm (120.0);
    p->setTimeSignature (3, 4);
    p->setCountIn (true);
    p->setMetronome (false);

    const double samplesPerBeat = sr * 60.0 / 120.0;               // 24000
    const int bar = (int) (3 * samplesPerBeat);                    // 3/4 -> 72000 Samples
    const int total = bar + (int) sr;                              // Vorzähler + 1 s Aufnahme

    p->startRecording();
    check (p->isRecording() && p->isCountingIn(), "Start: Vorzähler läuft");
    const auto r = run (*p, std::vector<float> ((size_t) total, 0.0f));

    // Klicks: Einsätze im Ausgang finden
    std::vector<int> onsets;
    for (int i = 1; i < total; ++i)
        if (std::abs (r.output[(size_t) i]) > 0.02f && (onsets.empty() || i - onsets.back() > 4000))
            onsets.push_back (i);

    bool onBeat = onsets.size() >= 3;
    for (size_t k = 0; onBeat && k < 3; ++k)
        onBeat = std::abs (onsets[k] - (int) (k * samplesPerBeat)) <= 2;
    check (onBeat, "Vorzähler: 3 Klicks auf den Schlägen eines 3/4-Takts (" + String ((int) onsets.size()) + " gefunden)");

    float firstPeak = 0.0f, secondPeak = 0.0f;
    for (int i = 0; i < 1000; ++i)
    {
        firstPeak = jmax (firstPeak, std::abs (r.output[(size_t) i]));
        secondPeak = jmax (secondPeak, std::abs (r.output[(size_t) (samplesPerBeat + i)]));
    }
    check (firstPeak > secondPeak * 1.2f, "erster Schlag im Takt ist betont");

    check (! p->isCountingIn(), "nach einem Takt: Vorzähler vorbei");
    const double recorded = p->getRecordingSeconds();
    check (std::abs (recorded * sr - (total - bar)) <= 1.0,
           "Aufnahme beginnt genau nach dem Vorzähler (" + String (recorded, 4) + " s aufgenommen, erwartet 1 s)");
    check (onsets.size() == 3, "ohne Metronom: während der Aufnahme keine Klicks");
    p->stopRecording();

    // Metronom an: klickt auch während der Aufnahme weiter, Takt bleibt bestehen
    p->setMetronome (true);
    p->setCountIn (false);
    p->startRecording();
    const auto m = run (*p, std::vector<float> ((size_t) (sr * 2.0), 0.0f));
    int clicks = 0;
    for (int i = 1, last = -100000; i < (int) m.output.size(); ++i)
        if (std::abs (m.output[(size_t) i]) > 0.02f && i - last > 4000) { ++clicks; last = i; }
    check (clicks == 4, "Metronom: 4 Klicks in 2 s bei 120 BPM (" + String (clicks) + ")");
    check (p->getRecordingSeconds() > 1.99, "ohne Vorzähler: Aufnahme sofort");
    p->stopRecording();

    // Abbruch im Vorzähler: nichts aufgenommen, keine Analyse
    p->setCountIn (true);
    p->startRecording();
    run (*p, std::vector<float> ((size_t) (sr * 0.5), 0.0f));
    p->stopRecording();
    pump (50);
    check (! p->isRecording() && ! p->isAnalysing(), "Stopp im Vorzähler: nichts aufgenommen, keine Analyse");

    // Einstellungen werden mit dem Projekt gespeichert
    p->setUserBpm (93.5);
    MemoryBlock state;
    p->getStateInformation (state);
    auto copy = makeProcessor();
    copy->setStateInformation (state.getData(), (int) state.getSize());
    pump (100);
    check (std::abs (copy->getUserBpm() - 93.5) < 1.0e-6 && copy->getTimeSignature() == std::make_pair (3, 4)   // 20..300, eine Nachkommastelle (Critter Band)
           && copy->getCountIn() && copy->getMetronome(), "Tempo, Taktart, Vorzähler und Metronom wiederhergestellt");
}

/** Auto-Korrektur: nach der Analyse liegen versungene Töne auf der Tonart. */
void testAutoCorrect()
{
    std::printf ("\nAuto-Korrektur nach der Analyse\n");
    auto p = makeProcessor();
    p->setCountIn (false);
    p->setAutoCorrect (true);
    p->params.getParameter ("root")->setValueNotifyingHost (p->params.getParameter ("root")->convertTo0to1 (0.0f));                     // C
    p->params.getParameter ("scale")->setValueNotifyingHost (p->params.getParameter ("scale")->convertTo0to1 ((float) hb::scales::major)); // Dur

    // C D Dis(versungen) F G Gis(versungen)
    std::vector<SungNote> m;
    double t = 0.3;
    for (int note : { 60, 62, 63, 65, 67, 68 })
    {
        m.push_back ({ (float) note, t, 0.4, 25.0f });
        t += 0.55;
    }
    const auto audio = render (m, sr, t + 0.4, false, -20.0f, -60.0f, 9);

    p->startRecording();
    run (*p, audio);
    p->stopRecording();
    for (int i = 0; i < 400 && p->isAnalysing(); ++i)
        pump (20);
    pump (50);

    const auto& notes = p->getSequence().notes;
    bool allInScale = ! notes.empty();
    for (const auto& n : notes)
        allInScale = allInScale && hb::scales::contains (n.pitch, 0, hb::scales::major);
    std::printf ("  %s\n", p->getAnalysisInfo().toRawUTF8());
    check (notes.size() == m.size(), "alle 6 Töne erkannt");
    check (allInScale, "alle Noten liegen in C-Dur");
    check (p->getAnalysisInfo().contains ("into the key") || p->getAnalysisInfo().contains ("Tonart"), "Hinweis nennt die korrigierten Töne (EN oder DE)");
}

void testPreview (HummingbirdProcessor& p)
{
    std::printf ("\nVorhören\n");
    const auto expected = p.getSequence().notes.size();
    p.params.getParameter ("live")->setValueNotifyingHost (0.0f);
    p.previewWithVoice = false;
    p.startPreview (0.0);

    const std::vector<float> silence ((size_t) (sr * 6.0), 0.0f);
    const auto r = run (p, silence);

    check (r.noteOns.size() == expected, "alle " + String ((int) expected) + " Noten abgespielt (" + String ((int) r.noteOns.size()) + ")");
    check (rmsDb (r.output, 0.3, 4.0) > -50.0f, "Instrument klingt beim Vorhören");
    check (! p.isPreviewing(), "Vorhören endet von selbst");

    // Akkordspur: aus der Melodie erzeugen (rückgängig machbar), beim Vorhören auf Kanal 2
    std::printf ("\nAkkordspur\n");
    p.setSequence (p.getSequence (0), "test", false, 1);   // Bee hat ihre eigene Spur: Melodie dorthin kopieren
    p.generateChords();
    const auto chordCount = p.getSequence (1).chords.size();
    check (chordCount > 0, "Akkorde aus der Melodie erzeugt (" + String ((int) chordCount) + ")");
    size_t chordNotes = 0;
    for (const auto& c : p.getSequence (1).chords) chordNotes += c.pitches().size();
    p.startPreview (0.0);
    MidiBuffer midi;
    AudioBuffer<float> buffer (2, blockSize);
    int onCh1 = 0, onCh2 = 0;
    for (int pos = 0; pos < (int) (sr * 6.0); pos += blockSize)
    {
        buffer.clear();
        midi.clear();
        p.processBlock (buffer, midi);
        for (const auto m : midi)
            if (m.getMessage().isNoteOn())
                (m.getMessage().getChannel() == 2 ? onCh2 : onCh1)++;
    }
    check (onCh1 == (int) expected && onCh2 == (int) chordNotes, "Vorhören: Melodie Kanal 1, " + String ((int) chordNotes) + " Akkordtöne Kanal 2 ("
                                                                       + String (onCh2) + ")");
    p.getUndoManager (1).undo();
    check (p.getSequence (1).chords.empty(), "Akkorde erzeugen ist rückgängig machbar");
    p.params.getParameter ("live")->setValueNotifyingHost (1.0f);
}

void testState (HummingbirdProcessor& p, bool expectInstrument)
{
    std::printf ("\nZustand speichern/laden\n");
    p.params.getParameter ("range")->setValueNotifyingHost (1.0f);   // Hoch
    p.params.getParameter ("octave")->setValueNotifyingHost (p.params.getParameter ("octave")->convertTo0to1 (1.0f));

    MemoryBlock state;
    p.getStateInformation (state);

    auto copy = makeProcessor();
    copy->setStateInformation (state.getData(), (int) state.getSize());
    pump (100);

    {
        const auto& a = copy->getSequence();
        const auto& b = p.getSequence();
        if (! (a == b))
        {
            std::printf ("    bpm %f/%f offset %f/%f notes %d/%d\n", a.bpm, b.bpm, a.audioOffset, b.audioOffset, (int) a.notes.size(), (int) b.notes.size());
            for (size_t i = 0; i < jmin (a.notes.size(), b.notes.size()); ++i)
                if (! (a.notes[i] == b.notes[i]))
                    std::printf ("    %d: %d %.17g %.17g %d | %d %.17g %.17g %d\n", (int) i, a.notes[i].pitch, a.notes[i].start,
                                 a.notes[i].length, a.notes[i].velocity, b.notes[i].pitch, b.notes[i].start, b.notes[i].length, b.notes[i].velocity);
        }
    }
    check (copy->getSequence() == p.getSequence(), "Notenspur wiederhergestellt");
    check ((int) copy->params.getRawParameterValue ("range")->load() == 2, "Stimmlage wiederhergestellt");
    check ((int) copy->params.getRawParameterValue ("octave")->load() == 1, "Oktave wiederhergestellt");
    if (expectInstrument)
        check (copy->hasInstrument() && copy->getInstrumentName() == p.getInstrumentName(),
               "Instrument \"" + p.getInstrumentName() + "\" wieder geladen");

    p.params.getParameter ("range")->setValueNotifyingHost (0.5f);
    p.params.getParameter ("octave")->setValueNotifyingHost (0.5f);
}
}

//==============================================================================
/** Farben "Critter Band" (HANDOFF §1, §3): Kontraste nach WCAG AA. Text >= 4,5:1, auch 11-px-Grautexte; fette
    Ziffern/Schrift auf vom Design fest vorgegebenen Akzentflächen (Aufnahmetaste, blauer Nummernkreis, Moll-Pille)
    >= 3:1 und dem Nutzer als Abweichung gemeldet. */
void testSkinContrast (bool dark)
{
    namespace c = cb::colour;
    cb::theme::apply (dark);
    std::printf (dark ? "\nKontraste Critter Band (dunkel)\n" : "\nKontraste Critter Band (hell)\n");
    const auto pk = [dark] (uint32 light, uint32 night) { return Colour (dark ? night : light); };
    const auto pair = [] (const String& name, Colour text, Colour background, double minimum = 4.5)
    {
        const auto ratio = ds::contrastRatio (text, background);
        check (ratio >= minimum, name + " " + String (ratio, 2) + ":1" + (minimum < 4.5 ? " (Entwurfsfarbe, min. 3:1)" : ""));
    };

    pair ("Text auf Karte", c::text, c::card);
    pair ("Tastentext auf Taste", c::keyText, c::card);
    pair ("Tastentext auf Hover", c::keyText, c::keyHover);
    pair ("Grautext #5B6068 auf Karte", c::muted, c::card);
    pair ("Grautext #5B6068 auf Feld", c::muted, c::field);
    pair ("Grautext #5B6068 auf Segmentspur", c::muted, c::track);
    pair ("Grautext #6B7280 auf Karte (11 px)", c::muted2, c::card);
    pair ("Text auf Feld", c::text, c::field);
    pair ("Lineal-Grautext auf Roll", c::muted, pk (0xfffafbfc, 0xff222427));
    pair ("Klaviatur-Text auf weißer Taste (Roll)", c::muted, pk (0xffffffff, 0xff3a3d42));
    pair ("Text auf Kopfzeile", c::text, c::card);
    pair ("Grautext auf Seitenhintergrund", c::muted, c::page);
    pair ("Notenname auf Melodie-Note", Colour (0xff0b2e55), c::melodyNote);
    pair ("Notenname auf aktiver Note", Colour (0xff0b2e55), c::melodyActive);
    pair ("Klaviatur: schwarze Taste", Colour (0xffc9cdd3), c::blackKey);
    pair ("Klavier-Popover: Ton außerhalb der Tonart", c::blackKeyOff, c::blackKey);
    pair ("Akkordleiste AKKORD", c::stripText, pk (0xfffbf8f0, 0xff2a2722));
    pair ("Live-Klaviatur: C-Name auf Skalentaste", dark ? c::text : c::muted, pk (0xffffffff, 0xff4a4d53));
    pair ("Live-Klaviatur: Name auf leuchtender Taste", Colour (0xff16181b), c::chordNote);
    pair ("Badge neu", c::newText, c::newBg);
    pair ("Grauweiß auf dunkler Akkord-Box", c::ink.interpolatedWith (Colours::white, 0.6f), c::ink);
    pair ("Drum-Pad-Name", Colours::white, c::padBg);
    pair ("Aufnehmen: Weiß auf #E5445F (fett)", Colours::white, c::record, 3.0);

    for (int a = 0; a < cb::numAnimals; ++a)
    {
        const auto& st = cb::style (a);
        const String name (st.nameKey);
        pair (name + ": Text auf Seitenhintergrund", c::text, st.pageBg);
        pair (name + ": Weiß auf Tinte (Reiter, Segmente, Generieren)", Colours::white, st.ink);
        pair (name + ": Text auf Zartton (gewählte Zeile)", c::text, st.soft);
        pair (name + ": Grautext auf Zartton (Hersteller)", c::muted, st.soft);
        pair (name + ": Ziffer im Nummernkreis", cb::badgeText (st.accent), st.accent, 3.0);
    }

    for (int q = 0; q < 3; ++q)
    {
        const auto& qs = cb::qualityStyle (q);
        pair ("Akkordname hell auf Box (Qualität " + String (q) + ")", qs.light, c::ink);
        pair ("Ton-Pille (Qualität " + String (q) + ")", c::ink, qs.c, q == 1 ? 3.0 : 4.5);
    }
    pair ("Akkordton-Text auf Gelb", c::ink, c::chordNote);
}

//==============================================================================
//==============================================================================
/** Zählt, was beim MIDI-Ausgang der App ankommt. */
struct CountingSink : hb::MidiSink
{
    void sendBlock (const juce::MidiBuffer& b) noexcept override
    {
        for (const auto m : b)
        {
            const auto msg = m.getMessage();
            if (msg.isNoteOn())
                notesOn[msg.getChannel()].push_back (msg.getNoteNumber());
        }
    }
    std::map<int, std::vector<int>> notesOn;
};

void testAppModes()
{
    std::printf ("\nApp: Mithören, Akkorde, Beatbox, MIDI-Ausgang\n");

    // Mithören aus: Noten gehen raus, die App bleibt still
    {
        auto p = makeProcessor (false);
        CountingSink sink;
        p->setMidiSink (&sink);
        const auto m = melody();
        const auto audio = render (m, sr, m.back().start + m.back().duration + 0.4, false, 0.0f, -60.0f, 3);
        const auto r = run (*p, audio);
        check (r.noteOns.size() == m.size(), "Mithören aus: Melodie als MIDI (" + String ((int) r.noteOns.size()) + ")");
        check (rmsDb (r.output, 0.1, 3.0) < -90.0f, "Mithören aus: kein Ton aus der App");
        check (sink.notesOn[1].size() == m.size(), "MIDI-Ausgang der App bekommt die Melodie auf Kanal 1");

        // Hummingbird spielt auch mit Bee-Schalter an nur die Melodie
        setParam (*p, "chords", 1.0f);
        sink.notesOn.clear();
        run (*p, audio);
        check (sink.notesOn[1].size() == m.size() && sink.notesOn[2].empty(), "Hummingbird Live: nur Melodie, keine Akkorde");

        // Bee: Akkorde dazu (C-Dur, aus der Tonart): Kanal 2
        p->setLiveAnimal (1);
        setParam (*p, "scale", 1.0f);
        sink.notesOn.clear();
        run (*p, audio);
        check (sink.notesOn[1].empty() && sink.notesOn[2].size() >= 3 * m.size(),
               "Bee: Melodie und Akkordtöne auf Bees Kanal 2, nichts auf Kanal 1 (" + String ((int) sink.notesOn[2].size()) + ")");
        check (p->getChordEngine().displayRoot.load() < 0, "nach dem letzten Ton: Akkord aus");

        // nur Akkorde (Melodie aus)
        setParam (*p, "melody", 0.0f);
        sink.notesOn.clear();
        run (*p, audio);
        check (sink.notesOn[1].empty() && ! sink.notesOn[2].empty(), "Melodie aus: nur Akkorde");

        // Vorhören geht nicht an den MIDI-Ausgang der App
        setParam (*p, "melody", 1.0f);
        hb::NoteSequence seq;
        seq.bpm = 120.0;
        seq.notes.push_back ({ 60, 0.0, 1.0, 100 });
        p->applySequence (seq);
        sink.notesOn.clear();
        p->startPreview (0.0);
        run (*p, std::vector<float> ((size_t) (sr * 1.0), 0.0f));
        p->stopPreview();
        run (*p, std::vector<float> ((size_t) blockSize * 2, 0.0f));
        check (sink.notesOn.empty(), "Vorhören bleibt in der App");
        p->setMidiSink (nullptr);
    }

    // Beatbox-Modus: Laute -> Kanal 10, keine Melodie
    {
        auto p = makeProcessor (false);
        CountingSink sink;
        p->setMidiSink (&sink);
        setParam (*p, "mode", (float) HummingbirdProcessor::modeBeatbox);
        p->setLiveAnimal (2);   // Frog offen

        std::mt19937 rng (5);
        std::vector<float> audio ((size_t) (2.5 * sr), 0.0f);
        chordbeat::addKick (audio, sr, 0.2, -12.0f, rng);
        chordbeat::addHat (audio, sr, 0.7, -16.0f, rng);
        chordbeat::addSnare (audio, sr, 1.2, -12.0f, rng);
        chordbeat::addKick (audio, sr, 1.7, -12.0f, rng);
        const auto tone = render ({ { 57.0f, 2.0, 0.4, 0.0f } }, sr, 2.5, false);   // dazwischen gesungen: kein Melodie-Ton
        for (size_t i = 0; i < audio.size(); ++i) audio[i] += tone[i];
        run (*p, audio);

        check (sink.notesOn[10] == std::vector<int> ({ 36, 42, 38, 36 }) || (sink.notesOn[10].size() >= 4
               && std::vector<int> (sink.notesOn[10].begin(), sink.notesOn[10].begin() + 4) == std::vector<int> ({ 36, 42, 38, 36 })),
               "Beatbox: Kick, Hi-Hat, Snare, Kick auf Kanal 10");
        check (sink.notesOn[1].empty(), "Beatbox: keine Melodie-Noten");

        // eigene Drum-Noten und Kanal
        setParam (*p, "kickNote", 35.0f);
        setParam (*p, "drumChannel", 11.0f);
        sink.notesOn.clear();
        std::vector<float> kick ((size_t) (0.6 * sr), 0.0f);
        chordbeat::addKick (kick, sr, 0.1, -12.0f, rng);
        run (*p, kick);
        check (sink.notesOn[11] == std::vector<int> ({ 35 }), "eigene Kick-Note 35 auf Kanal 11");

        // Zustand: Modus, Noten und Profil bleiben
        hb::beatbox::Profile profile;
        profile.count = { 1, 1, 1 };
        profile.centre[0] = { 0.7f, 0.1f, 0.0f, 0.02f };
        profile.centre[1] = { 0.1f, 0.6f, 0.1f, 0.2f };
        profile.centre[2] = { 0.0f, 0.2f, 0.7f, 0.8f };
        p->getBeatbox().setProfile (profile);
        p->storeBeatboxProfile();
        MemoryBlock state;
        p->getStateInformation (state);
        auto copy = makeProcessor (false);
        copy->setStateInformation (state.getData(), (int) state.getSize());
        pump (50);
        check ((int) copy->params.getRawParameterValue ("mode")->load() == HummingbirdProcessor::modeBeatbox
               && (int) copy->params.getRawParameterValue ("kickNote")->load() == 35, "Zustand: Beatbox-Modus und Kick-Note");
        check (copy->getBeatbox().getProfile().isComplete(), "Zustand: eingelerntes Beatbox-Profil");
        p->setMidiSink (nullptr);
    }
}


//==============================================================================
/** Critter Band: Akkord pro Note, Instrument je Tier, Drum-Aufnahme des Froschs, MIDI-Export mit drei Spuren. */
void testCritterApp()
{
    std::printf ("\nCritter Band: Tiere, Akkordspur, Drums\n");
    auto p = makeProcessor();
    p->setCountIn (false);
    p->setLiveAnimal (1);   // Bee offen: setSequence/getSequence ohne Tier gelten der Bee
    setParam (*p, "root", 0.0f);
    setParam (*p, "scale", (float) hb::scales::major);

    // Akkordspur: ein Akkord pro Note (gleicher Start, gleiche Länge), 3 bzw. 4 Töne inkl. Melodie
    hb::NoteSequence seq;
    seq.bpm = 100.0;
    seq.notes = { { 69, 0.0, 2.0, 100 }, { 72, 2.0, 1.0, 100 }, { 67, 3.0, 1.0, 100 } };
    p->setSequence (seq, "test");
    p->setChordsFour (false);
    p->generateChords();
    const auto& chords = p->getSequence().chords;
    bool same = chords.size() == seq.notes.size();
    for (size_t i = 0; same && i < chords.size(); ++i)
        same = std::abs (chords[i].start - seq.notes[i].start) < 1.0e-9 && std::abs (chords[i].length - seq.notes[i].length) < 1.0e-9
            && chords[i].pitches().size() == 2;
    check (same, "Generieren: ein Akkord pro gesungener Note, 2 Akkordtöne + Melodie");
    check (chords[0].root == 9 && chords[0].quality == 1 && chords[0].pitches() == std::vector<int> { 60, 64 }, "A5 in C-Dur: Am mit C5 und E5 darunter");
    p->setChordsFour (true);
    check (p->getSequence().chords[0].quality == 6 && p->getSequence().chords[0].pitches() == std::vector<int> { 60, 64, 67 },
           "Töne 4: Am7 mit C5, E5, G5");
    check (p->getChordsFour() && (int) p->params.getRawParameterValue ("chordType")->load() == hb::chords::diatonicSeventh,
           "Töne 3|4 gilt live und in der Akkordspur");

    // Instrument und Lautstärke je Tier
    check (HummingbirdProcessor::builtInName (0) != HummingbirdProcessor::builtInName (1)
           && HummingbirdProcessor::builtInName (1) != HummingbirdProcessor::builtInName (2), "eingebaut: Flöte, Waben-Pad, Teich-Kit");
    setParam (*p, "volume", -36.0f);   // Hummingbird stumm: die Akkorde müssen trotzdem klingen (eigene Lautstärke)
    p->setLiveAnimal (1);              // Bee offen
    p->playNotes (1, { 60, 64, 67 }, 110, 0.5);
    const std::vector<float> silence ((size_t) (sr * 0.4), 0.0f);
    const auto padOut = run (*p, silence);
    check (rmsDb (padOut.output, 0.05, 0.35) > -60.0f, "Akkord-Kanal spielt das Instrument der Biene");
    setParam (*p, "chordVolume", -36.0f);
    pump (700);
    p->playNotes (1, { 60, 64, 67 }, 110, 0.5);
    const auto quiet = run (*p, silence);
    check (rmsDb (quiet.output, 0.05, 0.35) < rmsDb (padOut.output, 0.05, 0.35) - 20.0f, "Lautstärke der Biene ist eigen");
    setParam (*p, "volume", 0.0f);
    setParam (*p, "chordVolume", 0.0f);

    // Frog · Aufnehmen: Beatbox über die Aufnahme -> Drum-Spur (Melodie bleibt)
    std::mt19937 rng (7);
    std::vector<float> beat ((size_t) (sr * 3.0), 0.0f);
    chordbeat::addKick (beat, sr, 0.3, -12.0f, rng);
    chordbeat::addSnare (beat, sr, 0.9, -12.0f, rng);
    chordbeat::addHat (beat, sr, 1.5, -16.0f, rng);
    chordbeat::addKick (beat, sr, 2.1, -12.0f, rng);
    const auto melodyBefore = p->getSequence().notes;
    p->startRecording (HummingbirdProcessor::recordDrums);
    run (*p, beat);
    p->stopRecording();
    for (int i = 0; i < 300 && p->isAnalysing(); ++i)
        pump (20);
    pump (50);
    const auto& drums = p->getSequence (2).drums;   // eigene Spur des Froschs
    int kicks = 0, snares = 0, hats = 0;
    for (const auto& d : drums)
    {
        if (d.pitch == 36) ++kicks;
        else if (d.pitch == 38) ++snares;
        else if (d.pitch == 42) ++hats;
    }
    std::printf ("  %s\n", p->getAnalysisInfo().toRawUTF8());
    check (drums.size() == 4 && kicks == 2 && snares == 1 && hats == 1, "Drum-Aufnahme: 2 Kick, 1 Snare, 1 Hi-Hat (" + String ((int) drums.size()) + " Treffer)");
    check (p->getSequence().notes == melodyBefore, "Drum-Aufnahme lässt die Melodie stehen");

    // MIDI-Datei: Melodie Kanal 1, Akkorde Kanal 2, Drums Kanal 10
    auto combined = p->getSequence (1);
    combined.drums = p->getSequence (2).drums;
    const auto file = hb::sequence::toMidiFile (combined);
    bool channelsOk = file.getNumTracks() == 3;
    const int expectCh[3] = { 1, 2, 10 };
    for (int t = 0; channelsOk && t < 3; ++t)
        for (auto* e : *file.getTrack (t))
            if (e->message.isNoteOn())
                channelsOk = channelsOk && e->message.getChannel() == expectCh[t];
    check (channelsOk, "MIDI-Export: drei Spuren auf Kanal 1, 2 und 10");

    // Zustand: Drums und Akkord-Melodie bleiben erhalten
    MemoryBlock state;
    p->getStateInformation (state);
    auto copy = makeProcessor();
    copy->setStateInformation (state.getData(), (int) state.getSize());
    pump (50);
    check (copy->getSequence (2).drums.size() == drums.size() && copy->getSequence (1).chords.size() == 3
           && copy->getSequence (1).chords[0].melody == 69 && copy->getSequence (1).chords[0].notes == 4, "Zustand: Drums und Akkordspur gespeichert");
}

/** Tempo-Popover (Rückmeldung 08.12.): nach dem Eintippen funktionieren Pfeile und Tap weiter; Esc verwirft. */
void testTempoPopover()
{
    std::printf ("\nTempo-Popover\n");
    auto p = makeProcessor();
    p->setUserBpm (96.0);
    std::vector<double> applied;
    cb::TempoPopover pop (*p, cb::Animal::bee, [&] (double v) { applied.push_back (v); p->setUserBpm (v); });
    auto& ed = pop.getEditor();

    ed.setText ("98,5", sendNotification);
    ed.keyPressed (KeyPress (KeyPress::returnKey));
    pump (30);   // TextEditor meldet Enter/Esc asynchron
    check (std::abs (p->getUserBpm() - 98.5) < 1.0e-6, "eintippen + Enter: 98,5 BPM");

    ed.keyPressed (KeyPress (KeyPress::upKey));
    check (std::abs (p->getUserBpm() - 100.0) < 1.0e-6 && ed.getText() == "100", "nach dem Eintippen: Pfeil hoch geht weiter, Feld zeigt 100");
    ed.keyPressed (KeyPress (KeyPress::downKey));
    check (std::abs (p->getUserBpm() - 99.0) < 1.0e-6, "Pfeil runter: 99");

    ed.setText ("150", sendNotification);
    ed.keyPressed (KeyPress (KeyPress::escapeKey));
    pump (30);   // TextEditor meldet Enter/Esc asynchron
    pop.commitTyped();   // Esc verwirft: auch das Schließen übernimmt nichts
    check (std::abs (p->getUserBpm() - 99.0) < 1.0e-6, "Esc bricht ab");

    ed.setText ("140", sendNotification);
    pop.commitTyped();   // Klick daneben
    check (std::abs (p->getUserBpm() - 140.0) < 1.0e-6, "Klick daneben übernimmt den getippten Wert");

    ed.setText ("500", sendNotification);
    pop.commitTyped();
    check (std::abs (p->getUserBpm() - 140.0) < 1.0e-6, "ungültiger Wert (500) wird nicht übernommen");

    ed.setText ("90", sendNotification);   // getippt, dann Tap: Tap gilt
    for (int i = 0; i < 4; ++i)
    {
        pop.getTapButton().onClick();
        if (i < 3) Thread::sleep (500);
    }
    check (std::abs (p->getUserBpm() - 120.0) <= 3.0, "Tap nach dem Eintippen: ~120 BPM (" + String (p->getUserBpm(), 1) + ")");
    check (ed.getText() == cb::TempoButton::format (p->getUserBpm()), "Feld zeigt das getappte Tempo");
}

/** Edit Mode (Rückmeldung 08.12.): Klick setzt Noten (am Raster), Ziehen = Länge, Doppel-/Rechtsklick löscht, mit Undo. */
MouseEvent mouseAt (Component& c, Point<float> pos, Point<float> downPos, int clicks = 1, ModifierKeys mods = {})
{
    auto source = Desktop::getInstance().getMainMouseSource();
    const auto now = Time::getCurrentTime();
    return MouseEvent (source, pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, downPos, now, clicks, pos != downPos);
}

void testEditMode()
{
    std::printf ("\nEdit Mode: Noten setzen\n");
    auto p = makeProcessor();
    p->setUserBpm (120.0);
    hb::NoteSequence empty;
    empty.bpm = 120.0;
    p->applySequence (empty);

    PianoRoll roll (*p, PianoRoll::Mode::melody);
    roll.setBounds (0, 0, 900, 500);
    roll.setGrid (0.25);
    roll.refresh();

    // Klick + Ziehen nach rechts: Note am Raster, Länge folgt der Maus
    const Point<float> down (300.0f, 200.0f), up (360.0f, 200.0f);
    roll.mouseDown (mouseAt (roll, down, down));
    roll.mouseDrag (mouseAt (roll, up, down));
    roll.mouseUp (mouseAt (roll, up, down));
    const auto& notes = p->getSequence().notes;
    const bool placed = notes.size() == 1 && std::abs (std::fmod (notes[0].start, 0.25)) < 1.0e-9 && notes[0].length > 0.25;
    check (placed, "Klick setzt eine Note am Raster, Ziehen macht sie länger (" + String ((int) notes.size()) + ")");

    // zweite Note per Klick, dann Undo
    const Point<float> second (600.0f, 120.0f);
    roll.mouseDown (mouseAt (roll, second, second));
    roll.mouseUp (mouseAt (roll, second, second));
    check (p->getSequence().notes.size() == 2, "zweiter Klick: zweite Note");
    p->getUndoManager().undo();
    check (p->getSequence().notes.size() == 1, "Undo nimmt die gesetzte Note zurück");

    // Rechtsklick löscht
    roll.refresh();
    roll.mouseDown (mouseAt (roll, down.translated (4.0f, 0.0f), down.translated (4.0f, 0.0f), 1, ModifierKeys (ModifierKeys::rightButtonModifier)));
    roll.mouseUp (mouseAt (roll, down.translated (4.0f, 0.0f), down.translated (4.0f, 0.0f), 1, ModifierKeys (ModifierKeys::rightButtonModifier)));
    check (p->getSequence().notes.empty(), "Rechtsklick löscht die Note");

    // gesetzte Noten laufen beim Vorhören wie aufgenommene
    roll.refresh();
    roll.mouseDown (mouseAt (roll, down, down));
    roll.mouseUp (mouseAt (roll, down, down));
    p->startPreview (0.0);
    const std::vector<float> silence ((size_t) (sr * 3.0), 0.0f);
    const auto r = run (*p, silence);
    check (r.noteOns.size() == 1, "gesetzte Note klingt beim Abspielen und geht als MIDI raus");

    // Frog: Klick setzt Treffer, Ziehen verschiebt, Doppelklick löscht
    cb::DrumLanes lanes (*p);
    lanes.setBounds (0, 0, 900, 450);
    lanes.setGrid (0.25);
    const Point<float> hitPos (400.0f, 60.0f), moved (520.0f, 60.0f);
    lanes.mouseDown (mouseAt (lanes, hitPos, hitPos));
    lanes.mouseUp (mouseAt (lanes, hitPos, hitPos));
    check (p->getSequence (2).drums.size() == 1 && p->getSequence (2).drums[0].pitch == 36, "Frog: Klick setzt einen Kick");
    const double before = p->getSequence (2).drums[0].start;
    lanes.mouseDown (mouseAt (lanes, hitPos, hitPos));
    lanes.mouseDrag (mouseAt (lanes, moved, hitPos));
    lanes.mouseUp (mouseAt (lanes, moved, hitPos));
    check (p->getSequence (2).drums.size() == 1 && p->getSequence (2).drums[0].start > before, "Frog: Ziehen verschiebt den Treffer");
    p->getUndoManager (2).undo();
    check (std::abs (p->getSequence (2).drums[0].start - before) < 1.0e-9, "Frog: Verschieben ist rückgängig machbar");
    lanes.mouseDoubleClick (mouseAt (lanes, hitPos, hitPos, 2));
    check (p->getSequence (2).drums.empty(), "Frog: Doppelklick löscht");

    // Radiergummi: rechte Taste gedrückt ziehen löscht jede Note auf dem Weg, ein Undo-Schritt
    const ModifierKeys right (ModifierKeys::rightButtonModifier);
    hb::NoteSequence none;
    none.bpm = 120.0;
    p->applySequence (none);
    roll.refresh();
    for (float x : { 300.0f, 450.0f, 600.0f })
    {
        const Point<float> at (x, 200.0f);
        roll.mouseDown (mouseAt (roll, at, at));
        roll.mouseUp (mouseAt (roll, at, at));
    }
    const Point<float> eraseFrom (290.0f, 205.0f), eraseTo (620.0f, 205.0f);
    roll.mouseDown (mouseAt (roll, eraseFrom, eraseFrom, 1, right));
    roll.mouseDrag (mouseAt (roll, eraseTo, eraseFrom, 1, right));
    roll.mouseUp (mouseAt (roll, eraseTo, eraseFrom, 1, right));
    check (p->getSequence().notes.empty(), "Radiergummi (Roll): rechte Taste ziehen löscht alle 3 Noten auf dem Weg");
    p->getUndoManager().undo();
    check (p->getSequence().notes.size() == 3, "Radiergummi: ein Undo holt alle 3 zurück");

    for (float x : { 300.0f, 420.0f, 540.0f })
    {
        const Point<float> at (x, 60.0f);
        lanes.mouseDown (mouseAt (lanes, at, at));
        lanes.mouseUp (mouseAt (lanes, at, at));
    }
    const auto drumCount = p->getSequence (2).drums.size();
    lanes.mouseDown (mouseAt (lanes, { 280.0f, 60.0f }, { 280.0f, 60.0f }, 1, right));
    lanes.mouseDrag (mouseAt (lanes, { 560.0f, 60.0f }, { 280.0f, 60.0f }, 1, right));
    lanes.mouseUp (mouseAt (lanes, { 560.0f, 60.0f }, { 280.0f, 60.0f }, 1, right));
    check (drumCount == 3 && p->getSequence (2).drums.empty(), "Radiergummi (Frog): löscht alle 3 Treffer auf dem Weg");
    p->getUndoManager (2).undo();
    check (p->getSequence (2).drums.size() == 3, "Radiergummi (Frog): ein Undo-Schritt");
}

/** Tonbereich folgt dem Gesang: tiefe Stimme (G2) und hohe Stimme (C7) werden sichtbar, bei Stille bleibt er stehen,
    "Fest" folgt nicht; Kolibri- und Bienen-Szene, Piano-Roll beim Aufnehmen, Ziehen am Notenrand. */
void testPitchFollow()
{
    std::printf ("\nTonbereich folgt dem Gesang\n");
    const auto contains = [] (const cb::PitchWindow& w, float n) { return w.low() <= n && n <= w.high(); };
    const float g2 = 31.0f, c7 = 84.0f;   // FL-Zählung: C5 = 60

    cb::PitchWindow w (19.0f, 3.0f, 60.0f);
    double t = 0.0;
    const auto run = [&] (float note, double seconds) { for (double end = t + seconds; t < end; t += 1.0 / 60.0) w.update (note, note, t); };
    check (! contains (w, g2), "Start bei C5: G2 noch nicht sichtbar");
    run (g2, 0.15);
    const float early = w.low();
    run (g2, 3.0);
    check (early > g2 && contains (w, g2) && w.low() <= g2 - 2.5f, "G2 gesungen: Bereich rollt weich hin (" + String (w.low(), 1) + " .. " + String (w.high(), 1) + ")");
    run (32.0f, 0.5);
    const float centre = w.getCentre();
    run (31.0f, 0.5);
    check (std::abs (w.getCentre() - centre) < 0.01f, "kleine Wechsel innerhalb des Rands: kein Zittern");
    run (-1.0f, 2.0);
    check (contains (w, g2), "Stille: Bereich bleibt stehen");
    run (c7, 3.0);
    check (contains (w, c7) && w.high() >= c7 + 2.5f, "hohe Stimme (C7): sichtbar mit Rand");
    w.setFollow (false);
    run (g2, 2.0);
    check (contains (w, c7) && ! contains (w, g2), "Fest: Bereich folgt nicht");

    // Kolibri-Szene: Beschriftung/Bahn folgen, der Kolibri bleibt im Feld
    {
        cb::FlightScene scene;
        scene.setBounds (0, 0, 600, 400);
        double st = 0.0;
        for (; st < 2.0; st += 1.0 / 60.0) { scene.setNote (31); scene.tick (st); }
        check (contains (scene.pitchWindow(), g2), "Hummingbird Live: G2 im sichtbaren Bereich");
    }
    // Bienen-Szene: Akkord unter tiefer Melodie
    {
        cb::SwarmScene scene;
        scene.setBounds (0, 0, 600, 400);
        scene.setActive (true);
        scene.setSounding (true);
        scene.setChord ({ 24, 28, 31 }, 0, -1);
        scene.setSungNote (31);
        for (double st = 0.0; st < 3.0; st += 1.0 / 60.0) scene.tick (st);
        check (contains (scene.pitchWindow(), 24.0f) && contains (scene.pitchWindow(), 31.0f), "Bee Live: tiefer Akkord (C2..G2) sichtbar");
    }
    // Piano-Roll (Edit, Aufnehmen): folgt dem gesungenen Ton, Ziehen am Notenrand rollt
    {
        auto p = makeProcessor();
        hb::NoteSequence seq;
        seq.bpm = 120.0;
        seq.notes = { { 72, 0.0, 1.0, 100 } };
        p->applySequence (seq);
        PianoRoll roll (*p, PianoRoll::Mode::melody);
        roll.setBounds (0, 0, 900, 300);
        roll.refresh();
        const auto visible = [&roll] (double n) { return n <= roll.getTopPitch() && n >= roll.getTopPitch() - roll.getVisibleRows() + 1.0; };
        check (! visible (31.0), "Piano-Roll: G2 anfangs außerhalb");
        double st = 0.0;
        for (int i = 0; i < 90; ++i, st += 1.0 / 60.0) { roll.pushRecordingPoint (st, 31.0f); roll.setTime (st); }
        check (visible (31.0), "Piano-Roll beim Aufnehmen: rollt zu G2 (oben " + String (roll.getTopPitch(), 1) + ")");
        const double top = roll.getTopPitch();
        const Point<float> a (20.0f, 150.0f), b (20.0f, 50.0f);
        roll.mouseDown (mouseAt (roll, a, a));
        roll.mouseDrag (mouseAt (roll, b, a));
        roll.mouseUp (mouseAt (roll, b, a));
        check (roll.getTopPitch() < top - 2.0, "Ziehen am Notenrand rollt den Tonbereich");
    }
}

/** Bee legato: ein gehaltener Ton gleitet von C4 nach E4 (FL: C4 = 48) -> der Akkord wechselt mit, klingt weiter, und
    die Bienen-Ziele ändern sich (früher beendete das Note-Off des alten Tons den neuen Akkord). */
void testBeeLegato()
{
    std::printf ("\nBee legato\n");
    // Akkord-Engine direkt: Note-On des neuen Tons vor dem Note-Off des alten
    {
        hb::ChordEngine engine;
        hb::ChordEngineSettings st;
        st.chords = true;
        st.melody = false;
        st.chord.type = hb::chords::diatonicTriad;
        st.chord.root = 0;
        st.chord.scale = hb::scales::major;
        engine.setSettings (st);
        MidiBuffer in, out;
        in.addEvent (MidiMessage::noteOn (1, 48, (uint8) 100), 0);
        engine.process (in, out);
        std::vector<int> first;
        for (int i = 0; i < engine.displayCount.load(); ++i) first.push_back (engine.displayNotes[(size_t) i].load());
        in.clear();
        in.addEvent (MidiMessage::noteOn (1, 52, (uint8) 100), 0);
        in.addEvent (MidiMessage::noteOff (1, 48), 0);
        engine.process (in, out);
        std::vector<int> second;
        for (int i = 0; i < engine.displayCount.load(); ++i) second.push_back (engine.displayNotes[(size_t) i].load());
        check (! first.empty() && ! second.empty() && first != second, "Legato C4 -> E4: neuer Akkord klingt weiter ("
               + String ((int) second.size()) + " Töne)");
        in.clear();
        in.addEvent (MidiMessage::noteOff (1, 52), 0);
        engine.process (in, out);
        check (engine.displayCount.load() == 0, "Note-Off des gehaltenen Tons beendet den Akkord");
    }

    // ganzer Weg: gesungener Ton gleitet ohne Absetzen, Bee-Szene bekommt neue Akkordtöne
    auto p = makeProcessor (false);
    p->setLiveAnimal (1);
    setParam (*p, "chords", 1.0f);
    setParam (*p, "scale", 1.0f);
    const auto voice = render ({ { 48.0f, 0.3, 0.9 }, { 52.0f, 1.2, 0.9, 0.0f, true } }, sr, 2.4, false);
    cb::SwarmScene scene;
    scene.setBounds (0, 0, 600, 400);
    scene.setActive (true);
    AudioBuffer<float> buffer (2, blockSize);
    MidiBuffer midi;
    std::vector<float> targetsC, targetsE;
    bool silentInGlide = false;
    for (int pos = 0; pos + blockSize <= (int) voice.size(); pos += blockSize)
    {
        for (int ch = 0; ch < 2; ++ch)
            buffer.copyFrom (ch, 0, voice.data() + pos, blockSize);
        midi.clear();
        p->processBlock (buffer, midi);
        const double t = (double) pos / sr;
        auto& engine = p->getChordEngine();
        std::vector<int> tones;
        for (int i = 0; i < engine.displayCount.load(); ++i) tones.push_back (engine.displayNotes[(size_t) i].load());
        std::sort (tones.begin(), tones.end());
        if (! tones.empty())
            scene.setChord (tones, 0, -1);
        scene.setSounding (! tones.empty());
        scene.tick (t);
        if (t > 0.9 && t < 1.0) targetsC = scene.beeTargetHeights();
        if (t > 1.9 && t < 2.0) targetsE = scene.beeTargetHeights();
        if (t > 1.3 && t < 2.0 && tones.empty()) silentInGlide = true;
    }
    check (! targetsC.empty() && ! targetsE.empty() && targetsC != targetsE, "gleiten C4 -> E4: Bienen-Ziele ändern sich");
    check (! silentInGlide, "nach dem Gleiten klingt der Akkord weiter (kein Abbruch durch das alte Note-Off)");
}

/** Bee spielt immer vollständige Akkorde: über eine Phrase mit Akkordwechseln (abgesetzt und legato) klingt auf Bees
    Kanal zu jedem Zeitpunkt genau der angezeigte Akkord (mind. 3 Töne), mit und ohne Schalter Melodie; im Edit Mode
    spielt Play ebenfalls nur vollständige Akkorde. */
void testBeeFullChords()
{
    std::printf ("\nBee: immer vollständige Akkorde\n");
    const std::vector<SungNote> phrase {
        { 60.0f, 0.30, 0.45 }, { 64.0f, 0.75, 0.45, 0.0f, true }, { 67.0f, 1.20, 0.45, 0.0f, true },
        { 65.0f, 1.80, 0.40 }, { 62.0f, 2.20, 0.45, 0.0f, true }, { 60.0f, 2.85, 0.50 } };
    const auto voice = render (phrase, sr, 3.8, false);

    for (const bool melodyOn : { true, false })
    {
        auto p = makeProcessor (false);
        p->setLiveAnimal (1);
        setParam (*p, "chords", 1.0f);
        setParam (*p, "scale", 1.0f);
        setParam (*p, "melody", melodyOn ? 1.0f : 0.0f);
        struct Sink : hb::MidiSink
        {
            std::set<int> on;
            void sendBlock (const MidiBuffer& b) noexcept override
            {
                for (const auto m : b)
                {
                    const auto msg = m.getMessage();
                    if (msg.isNoteOn()) on.insert (msg.getNoteNumber());
                    else if (msg.isNoteOff()) on.erase (msg.getNoteNumber());
                    else if (msg.isAllNotesOff()) on.clear();
                }
            }
        } sink;
        p->setMidiSink (&sink);
        AudioBuffer<float> buffer (2, blockSize);
        MidiBuffer midi;
        int blocks = 0, bad = 0, changes = 0;
        std::set<int> last;
        String firstBad;
        for (int pos = 0; pos + blockSize <= (int) voice.size(); pos += blockSize)
        {
            for (int ch = 0; ch < 2; ++ch)
                buffer.copyFrom (ch, 0, voice.data() + pos, blockSize);
            midi.clear();
            p->processBlock (buffer, midi);
            if (sink.on.empty())
                continue;
            ++blocks;
            auto& engine = p->getChordEngine();
            std::set<int> shown;
            for (int i = 0; i < engine.displayCount.load(); ++i) shown.insert (engine.displayNotes[(size_t) i].load());
            if (sink.on != shown || sink.on.size() < 3)
            {
                if (bad++ == 0)
                {
                    firstBad << String (pos / sr, 2) << " s: klingt";
                    for (int n : sink.on) firstBad << " " << n;
                    firstBad << ", angezeigt";
                    for (int n : shown) firstBad << " " << n;
                }
            }
            if (sink.on != last) ++changes;
            last = sink.on;
        }
        p->setMidiSink (nullptr);
        check (blocks > 50 && bad == 0 && changes >= 4, String ("Live, Melodie ") + (melodyOn ? "an" : "aus") + ": jeder Zeitpunkt ein vollständiger Akkord ("
               + String (changes) + " Wechsel" + (bad > 0 ? ", " + String (bad) + " Fehler, " + firstBad : String()) + ")");
    }

    // Edit Mode: Play in Bee
    {
        auto p = makeProcessor (false);
        p->previewWithVoice = false;
        hb::NoteSequence seq;
        seq.bpm = 120.0;
        seq.notes = { { 72, 0.0, 1.0, 100 }, { 76, 1.0, 1.0, 100 }, { 79, 2.0, 1.0, 100 }, { 77, 3.0, 1.0, 100 } };
        p->setSequence (seq, "test", true, 1);   // Bee-Spur
        p->startPreview (0.0, HummingbirdProcessor::previewChords);
        AudioBuffer<float> buffer (2, blockSize);
        MidiBuffer midi;
        std::set<int> on;
        int bad = 0, blocks = 0;
        for (int pos = 0; pos < (int) (sr * 2.2); pos += blockSize)
        {
            buffer.clear();
            midi.clear();
            p->processBlock (buffer, midi);
            for (const auto m : midi)
            {
                const auto msg = m.getMessage();
                if (msg.getChannel() != 2) continue;
                if (msg.isNoteOn()) on.insert (msg.getNoteNumber());
                else if (msg.isNoteOff()) on.erase (msg.getNoteNumber());
            }
            if (! on.empty()) { ++blocks; if (on.size() < 3) ++bad; }
        }
        p->stopPreview();
        check (blocks > 20 && bad == 0, "Edit Mode, Play in Bee: immer vollständige Akkorde (mind. 3 Töne)");
    }
}

/** Bee beim Gleiten: Durchgangstöne lösen keinen Akkordwechsel aus, erst die Landung; Neueinsätze wechseln sofort;
    ein gehaltener Ton mit Vibrato wechselt nie. */
void testBeeSlide()
{
    std::printf ("\nBee: Gleiten abwarten\n");
    const int hold = (int) (0.090 * sr);   // Reaktion "mittel"
    hb::ChordEngineSettings st;
    st.chords = true;
    st.melody = true;
    st.melodyChannel = st.chordChannel = 2;
    st.chord.type = hb::chords::diatonicTriad;
    st.chord.root = 0;
    st.chord.scale = hb::scales::major;
    st.slideHoldSamples = hold;

    // Akkord-Engine direkt: C4 (48) gleitet in 300 ms Halbton für Halbton (legato) nach G4 (55)
    hb::ChordEngine engine;
    engine.setSettings (st);
    std::vector<int> roots;   // Folge der klingenden Akkord-Grundtöne
    long long now = 0;
    const auto step = [&] (MidiBuffer& in, int samples)
    {
        MidiBuffer out;
        engine.process (in, out);
        engine.advance (samples, out);
        in.clear();
        now += samples;
        const int r = engine.displayRoot.load();
        if (r >= 0 && (roots.empty() || roots.back() != r))
            roots.push_back (r);
    };
    MidiBuffer in;
    in.addEvent (MidiMessage::noteOn (1, 48, (uint8) 100), 0);
    step (in, 480);
    for (int n = 49; n <= 55; ++n)
    {
        for (int k = 0; k < 4; ++k) step (in, 480);   // ~40 ms je Halbton = 280 ms Gleiten
        in.addEvent (MidiMessage::noteOn (1, n, (uint8) 100), 0);
        in.addEvent (MidiMessage::noteOff (1, n - 1), 0);
        step (in, 480);
    }
    const auto rootsBeforeLanding = roots;
    for (int k = 0; k < 20; ++k) step (in, 480);   // auf G4 liegen bleiben
    check (rootsBeforeLanding.size() == 1 && roots.size() == 2 && roots[0] % 12 == 0 && roots[1] % 12 == 7,
           "Gleiten C4 -> G4 (300 ms): genau ein Akkordwechsel, bei G4 (" + String ((int) roots.size() - 1) + " Wechsel)");

    // harter Neueinsatz (nach Note-Off): sofort, ohne Wartezeit
    in.addEvent (MidiMessage::noteOff (1, 55), 0);
    step (in, 480);
    roots.clear();
    in.addEvent (MidiMessage::noteOn (1, 53, (uint8) 100), 0);
    MidiBuffer out;
    engine.process (in, out);
    in.clear();
    check (engine.displayRoot.load() >= 0 && engine.displayRoot.load() % 12 == 5, "harter Neueinsatz (F4): Akkord sofort");
    engine.advance (480, out);

    // Reaktion "schnell" ohne Abwarten wäre für jeden Durchgangston ein Akkord: zum Vergleich mit 0 ms
    {
        hb::ChordEngine quick;
        auto qs = st;
        qs.slideHoldSamples = 0;
        quick.setSettings (qs);
        int changes = 0, last = -1;
        MidiBuffer qin, qout;
        qin.addEvent (MidiMessage::noteOn (1, 48, (uint8) 100), 0);
        for (int n = 49; n <= 55; ++n)
        {
            qin.addEvent (MidiMessage::noteOn (1, n, (uint8) 100), 0);
            qin.addEvent (MidiMessage::noteOff (1, n - 1), 0);
            quick.process (qin, qout);
            quick.advance (480, qout);
            qin.clear();
            const int r = quick.displayRoot.load();
            if (r != last) { ++changes; last = r; }
        }
        check (changes > 2, "Vergleich ohne Abwarten: Zwischenakkorde (" + String (changes) + ")");
    }

    // ganzer Weg mit Stimme: gehaltener Ton mit Vibrato (±40 Cent) wechselt nie
    {
        auto p = makeProcessor (false);
        p->setLiveAnimal (1);
        setParam (*p, "chords", 1.0f);
        setParam (*p, "scale", 1.0f);
        const auto voice = render ({ { 57.0f, 0.3, 2.0, 40.0f } }, sr, 2.6, false);
        AudioBuffer<float> buffer (2, blockSize);
        MidiBuffer midi;
        std::vector<int> seen;
        for (int pos = 0; pos + blockSize <= (int) voice.size(); pos += blockSize)
        {
            for (int ch = 0; ch < 2; ++ch)
                buffer.copyFrom (ch, 0, voice.data() + pos, blockSize);
            midi.clear();
            p->processBlock (buffer, midi);
            const int r = p->getChordEngine().displayRoot.load();
            if (r >= 0 && (seen.empty() || seen.back() != r))
                seen.push_back (r);
        }
        check (seen.size() == 1, "gehaltener Ton mit Vibrato: kein Akkordwechsel (" + String ((int) seen.size()) + " Akkord)");
    }
}

/** Hummingbird beim Gleiten: die ausgegebene Note springt nicht über Zwischentöne, sondern wechselt bei der Landung;
    Neueinsätze sofort; Vibrato wechselt nie; der Kolibri folgt der ausgegebenen Note. */
void testBirdSlide()
{
    std::printf ("\nHummingbird: Gleiten abwarten\n");
    hb::ChordEngineSettings st;
    st.chords = false;
    st.melody = true;
    st.melodyWaits = true;
    st.melodyChannel = 1;
    st.slideHoldSamples = (int) (0.090 * sr);
    hb::ChordEngine engine;
    engine.setSettings (st);

    std::vector<int> ons;
    const auto step = [&] (MidiBuffer& in, int samples)
    {
        MidiBuffer out;
        engine.process (in, out);
        engine.advance (samples, out);
        in.clear();
        for (const auto m : out)
            if (m.getMessage().isNoteOn())
                ons.push_back (m.getMessage().getNoteNumber());
    };
    MidiBuffer in;
    in.addEvent (MidiMessage::noteOn (1, 48, (uint8) 100), 0);
    step (in, 480);
    for (int n = 49; n <= 55; ++n)
    {
        for (int k = 0; k < 4; ++k) step (in, 480);
        in.addEvent (MidiMessage::noteOn (1, n, (uint8) 100), 0);
        in.addEvent (MidiMessage::noteOff (1, n - 1), 0);
        step (in, 480);
    }
    const auto beforeLanding = ons;
    const int shownBefore = engine.outputMelody.load();
    for (int k = 0; k < 20; ++k) step (in, 480);
    check (beforeLanding == std::vector<int> { 48 } && ons == std::vector<int> { 48, 55 } && shownBefore == 48
           && engine.outputMelody.load() == 55, "Gleiten C4 -> G4 (300 ms): genau ein Notenwechsel, bei G4; Kolibri folgt der Ausgabe");

    in.addEvent (MidiMessage::noteOff (1, 55), 0);
    step (in, 480);
    check (engine.outputMelody.load() == -1, "Stimme aus: Note aus");
    ons.clear();
    in.addEvent (MidiMessage::noteOn (1, 53, (uint8) 100), 0);
    MidiBuffer out;
    engine.process (in, out);
    in.clear();
    bool immediate = false;
    for (const auto m : out) immediate = immediate || (m.getMessage().isNoteOn() && m.getMessage().getNoteNumber() == 53);
    check (immediate, "harter Neueinsatz (F4): Note sofort");
    engine.advance (480, out);

    // ganzer Weg mit Stimme: gehaltener Ton mit Vibrato (±40 Cent) -> genau eine Note
    {
        auto p = makeProcessor (false);
        p->setLiveAnimal (0);
        CountingSink sink;
        p->setMidiSink (&sink);
        run (*p, render ({ { 57.0f, 0.3, 2.0, 40.0f } }, sr, 2.6, false));
        p->setMidiSink (nullptr);
        check (sink.notesOn[1].size() == 1, "gehaltener Ton mit Vibrato: eine Note (" + String ((int) sink.notesOn[1].size()) + ")");
    }
}

/** Jedes Tier hat seine eigene Spur: Aufnahme bzw. Bearbeitung im Kolibri ändert die Bienen nicht (und umgekehrt),
    Ziehen kopiert, Undo gilt je Tier, ältere Zustände mit gemeinsamer Spur werden in getrennte Kopien aufgeteilt. */
void testSeparateTracks()
{
    std::printf ("\nGetrennte Spuren je Tier\n");
    auto p = makeProcessor();
    hb::NoteSequence bird;
    bird.notes = { { 60, 0.0, 1.0, 100 }, { 64, 1.0, 1.0, 100 } };
    p->setSequence (bird, "test", false, 0);
    check (p->getSequence (0).notes.size() == 2 && p->getSequence (1).notes.empty() && p->getSequence (2).drums.empty(),
           "Noten im Kolibri: Bienen und Frösche bleiben leer");

    hb::NoteSequence bee;
    bee.notes = { { 69, 0.0, 2.0, 100 } };
    p->setSequence (bee, "test", true, 1);
    check (p->getSequence (1).notes.size() == 1 && p->getSequence (1).chords.size() == 1 && p->getSequence (0).notes.size() == 2
           && p->getSequence (0).chords.empty(), "Noten in den Bienen (mit Akkord): der Kolibri bleibt unverändert");

    // Aufnahme-Analyse landet im aufnehmenden Tier (hier: Bee über die Demo-Spur, Kolibri unverändert)
    p->loadDemo (1);
    check (p->getSequence (1).notes.size() > 5 && p->getSequence (0).notes.size() == 2, "Spur der Bee neu: Kolibri unverändert");

    // Undo je Tier
    p->getUndoManager (0).undo();
    check (p->getSequence (0).notes.empty() && p->getSequence (1).notes.size() > 5, "Undo im Kolibri nimmt nur den Kolibri zurück");
    p->getUndoManager (0).redo();
    check (p->getSequence (0).notes.size() == 2, "Redo im Kolibri");

    // Ziehen kopiert: Kolibri-Spur als MIDI in die Bienen, danach Kolibri ändern -> Bienen bleiben
    p->getUndoManager (1).clearUndoHistory();
    const auto file = cb::DawButton::writeTempFile (*p, 0);
    check (p->importMidi (file, 1, 0.0, 0.25), "Kolibri-MIDI in die Bienen gezogen");
    const auto beeAfter = p->getSequence (1);
    check (beeAfter.notes.size() >= 2 && beeAfter.notes[0].pitch == 60, "Bienen haben eine Kopie der Melodie");
    auto changed = p->getSequence (0);
    changed.notes[0].pitch = 72;
    p->setSequence (changed, "test", false, 0);
    check (p->getSequence (1).notes[0].pitch == 60, "Kopie, keine Verknüpfung: Änderung im Kolibri ändert die Bienen nicht");
    p->getUndoManager (1).undo();
    check (p->getSequence (1).notes.size() == beeAfter.notes.size() - 2 || p->getSequence (1).notes.size() > 5,
           "Undo in den Bienen nimmt den Import zurück");
    file.deleteFile();

    // „In die DAW“ je Tier: nur die eigene Spur
    hb::NoteSequence drums;
    drums.drums = { { 36, 0.0, 0.25, 100 } };
    p->setSequence (drums, "test", false, 2);
    std::vector<hb::midiimport::ImportedNote> inFile;
    const auto frogFile = cb::DawButton::writeTempFile (*p, 2);
    hb::midiimport::read (frogFile, inFile);
    check (inFile.size() == 1 && inFile[0].channel == 10, "In die DAW (Frog): nur die Drums");
    frogFile.deleteFile();

    // Migration: alter Zustand mit gemeinsamer Spur (ohne "animal")
    {
        hb::NoteSequence shared;
        shared.notes = { { 62, 0.0, 1.0, 100 } };
        shared.chords = hb::sequence::chordsPerNote (shared.notes, 0, 1, false);
        shared.drums = { { 38, 1.0, 0.25, 100 } };
        auto src = makeProcessor();
        MemoryBlock state;
        src->getStateInformation (state);
        auto xml = AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize());
        while (auto* old = xml->getChildByName ("Sequence"))
            xml->removeChildElement (old, true);
        xml->addChildElement (shared.toValueTree().createXml().release());   // wie vor den getrennten Spuren
        MemoryBlock oldState;
        AudioProcessor::copyXmlToBinary (*xml, oldState);
        auto dst = makeProcessor();
        dst->setStateInformation (oldState.getData(), (int) oldState.getSize());
        pump (50);
        check (dst->getSequence (0).notes.size() == 1 && dst->getSequence (0).chords.empty() && dst->getSequence (0).drums.empty(),
               "Migration: Kolibri bekommt die Melodie");
        check (dst->getSequence (1).notes.size() == 1 && dst->getSequence (1).chords.size() == 1 && dst->getSequence (1).drums.empty(),
               "Migration: Bienen bekommen Melodie und Akkorde (eigene Kopie)");
        check (dst->getSequence (2).drums.size() == 1 && dst->getSequence (2).notes.empty(), "Migration: Frösche bekommen die Drums");
        // und neu gespeichert: je Tier
        MemoryBlock again;
        dst->getStateInformation (again);
        auto copy = makeProcessor();
        copy->setStateInformation (again.getData(), (int) again.getSize());
        pump (50);
        check (copy->getSequence (0).notes.size() == 1 && copy->getSequence (1).chords.size() == 1 && copy->getSequence (2).drums.size() == 1,
               "neues Format: Spuren je Tier gespeichert und geladen");
    }
}

/** MIDI hereinziehen: Akkorde gruppieren und aufs Raster setzen (Bee), reine Melodie harmonisieren, Drums zuordnen
    (Frog), Ablagestelle, ein Undo-Schritt; im Editor schaltet Verweilen über einem Reiter beim Ziehen das Tier um. */
namespace
{
    MidiFile makeMidi (const std::vector<std::tuple<int, double, double, int>>& notes)   // Ton, Start, Länge (Schläge), Kanal
    {
        MidiMessageSequence track;
        for (const auto& [pitch, start, length, channel] : notes)
        {
            track.addEvent (MidiMessage::noteOn (channel, pitch, (uint8) 100), start * 960.0);
            track.addEvent (MidiMessage::noteOff (channel, pitch), (start + length) * 960.0);
        }
        track.updateMatchedPairs();
        MidiFile file;
        file.setTicksPerQuarterNote (960);
        file.addTrack (track);
        return file;
    }

    File writeMidi (const MidiFile& m, const String& name)
    {
        const auto f = File::getSpecialLocation (File::tempDirectory).getChildFile (name);
        f.deleteFile();
        FileOutputStream out (f);
        m.writeTo (out, 1);
        return f;
    }

    cb::AnimalTabs* findTabs (Component& c)
    {
        if (auto* t = dynamic_cast<cb::AnimalTabs*> (&c))
            return t;
        for (auto* child : c.getChildren())
            if (auto* t = findTabs (*child))
                return t;
        return nullptr;
    }
}

void testMidiImport()
{
    std::printf ("\nMIDI hereinziehen\n");
    // Akkordfolge C - F - G, leicht neben dem Raster gespielt (Kanal 1, wie aus FL)
    const auto chordsMidi = makeMidi ({ { 60, 0.02, 2.0, 1 }, { 64, 0.0, 2.0, 1 }, { 67, 0.01, 2.0, 1 },
                                        { 65, 2.03, 2.0, 1 }, { 69, 1.98, 2.0, 1 }, { 72, 2.0, 2.0, 1 },
                                        { 67, 4.0, 1.9, 1 }, { 71, 4.02, 1.9, 1 }, { 74, 3.99, 1.9, 1 } });
    {
        auto p = makeProcessor();
        p->setLiveAnimal (1);
        p->getUndoManager().clearUndoHistory();
        check (p->importMidi (chordsMidi, 1, 0.0, 0.25), "Bee: Akkordfolge übernommen");
        const auto& s = p->getSequence();
        bool grouped = s.chords.size() == 3 && s.notes.size() == 3;
        for (size_t i = 0; grouped && i < 3; ++i)
            grouped = std::abs (s.chords[i].start - 2.0 * (double) i) < 1.0e-6 && s.chords[i].pitches().size() == 2
                   && std::abs (s.notes[i].start - 2.0 * (double) i) < 1.0e-6;
        check (grouped, "Bee: gleichzeitige Töne = ein Akkord, Einsätze aufs Raster (0, 2, 4)");
        check (grouped && s.notes[0].pitch == 67 && s.notes[1].pitch == 72 && s.notes[2].pitch == 74,
               "Bee: höchster Ton = Melodienote (G, C, D)");
        check (grouped && s.chords[0].root == 0 && s.chords[1].root == 5 && s.chords[2].root == 7 && s.chords[0].quality == 0,
               "Bee: Akkorde erkannt (C, F, G)");
        p->getUndoManager().undo();
        check (p->getSequence().notes.empty() && p->getSequence().chords.empty(), "Undo nimmt den Import zurück");
    }
    {
        // reine Melodie in Bee: harmonisiert (Melodie + automatische Akkorde)
        auto p = makeProcessor();
        p->setLiveAnimal (1);
        check (p->importMidi (makeMidi ({ { 60, 0.0, 1.0, 1 }, { 64, 1.0, 1.0, 1 }, { 67, 2.0, 1.0, 1 } }), 1, 0.0, 0.25)
               && p->getSequence().notes.size() == 3 && p->getSequence().chords.size() == 3,
               "Bee: Melodie allein wird harmonisiert (3 Noten, 3 Akkorde)");
        // Kolibri: aus Akkorden bleibt die oberste Stimme
        auto q = makeProcessor();
        check (q->importMidi (chordsMidi, 0, 0.0, 0.25) && q->getSequence().notes.size() == 3 && q->getSequence().notes[2].pitch == 74,
               "Hummingbird: oberste Stimme als Melodie");
        // Ablagestelle: Takt 3 (Schlag 8), leere Takte am Dateianfang fallen weg
        auto r = makeProcessor();
        r->importMidi (makeMidi ({ { 62, 4.0, 1.0, 1 } }), 0, 8.0, 0.25);
        check (r->getSequence().notes.size() == 1 && std::abs (r->getSequence().notes[0].start - 8.0) < 1.0e-6,
               "Ablage bei Schlag 8: Inhalt beginnt dort (leerer Takt der Datei fällt weg)");
    }
    {
        // Frog: GM-Noten und Verwandte auf Kick, Snare, Hi-Hat
        auto p = makeProcessor();
        p->importMidi (makeMidi ({ { 35, 0.0, 0.1, 10 }, { 40, 1.0, 0.1, 10 }, { 46, 1.5, 0.1, 10 }, { 38, 3.0, 0.1, 10 } }), 2, 0.0, 0.25);
        const auto& d = p->getSequence (2).drums;
        check (d.size() == 4 && d[0].pitch == 36 && d[1].pitch == 38 && d[2].pitch == 42 && d[3].pitch == 38,
               "Frog: Kick 35 -> 36, Snare 40 -> 38, Hi-Hat offen 46 -> 42");
    }

    // Editor: Ziehen über den Bee-Reiter schaltet nach kurzer Zeit um, Loslassen importiert in Bee
    {
        auto p = makeProcessor();
        p->uiState.setProperty ("animal", 0, nullptr);
        p->uiState.setProperty ("recordMode", true, nullptr);
        std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
        auto* ed = dynamic_cast<HummingbirdEditor*> (editor.get());
        auto* tabs = ed != nullptr ? findTabs (*ed) : nullptr;
        if (ed != nullptr && tabs != nullptr)
        {
            Point<float> beeTab;
            for (float x = 0.0f; x < (float) tabs->getWidth(); x += 2.0f)
                if (tabs->tabAt ({ x, tabs->getHeight() * 0.5f }) == 1) { beeTab = { x + 8.0f, tabs->getHeight() * 0.5f }; break; }
            const auto overTab = ed->getLocalPoint (tabs, beeTab).roundToInt();
            const auto file = writeMidi (chordsMidi, "critter-import-test.mid");
            const StringArray files { file.getFullPathName() };
            check (ed->isInterestedInFileDrag (files) && ! ed->isInterestedInFileDrag ({ "a.wav" }), "nimmt .mid an, keine anderen Dateien");
            ed->fileDragEnter (files, overTab.x, overTab.y);
            pump (100);
            const bool notYet = ed->getAnimal() == 0;
            for (int i = 0; i < 10; ++i) { ed->fileDragMove (files, overTab.x, overTab.y); pump (50); }
            check (notYet && ed->getAnimal() == 1 && ed->isRecordMode(), "Verweilen über dem Bee-Reiter (> 0,4 s) schaltet beim Ziehen auf Bee");
            const auto middle = Point<int> (ed->getWidth() / 2, ed->getHeight() / 2);
            ed->fileDragMove (files, middle.x, middle.y);
            ed->filesDropped (files, middle.x, middle.y);
            check (p->getSequence().chords.size() == 3 && ed->getAnimal() == 1, "Loslassen auf der Bee-Fläche importiert die Akkorde");
            file.deleteFile();
        }
        else
            check (false, "Editor und Reiter gefunden");
        p->editorBeingDeleted (editor.get());
        editor = nullptr;
    }
}

/** Hell / Dunkel: die Wahl (System, Hell, Dunkel) färbt sofort um, steht im Zustand und gilt beim nächsten Öffnen. */
void testThemeSwitch()
{
    std::printf ("\nDarstellung hell / dunkel\n");
    auto p = makeProcessor();
    std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
    check (! cb::theme::isDark() && cb::colour::card == Colours::white, "Start hell (Tests erzwingen hell)");

    p->uiState.setProperty ("theme", "dark", nullptr);
    ds::Theme::get().setMode (ds::ThemeMode::dark);   // wie der Segment-Schalter in den Einstellungen
    pump (30);                                          // ds::Theme meldet den Wechsel asynchron
    check (cb::theme::isDark() && cb::colour::card != Colours::white && cb::style (0).pageBg.getBrightness() < 0.2f,
           "Dunkel: Karten, Text und Seitenhintergrund dunkel");

    // Zustand speichern und in einen neuen Prozessor laden: dunkel bleibt
    MemoryBlock state;
    p->getStateInformation (state);
    p->editorBeingDeleted (editor.get());
    editor = nullptr;
    ds::Theme::get().setMode (ds::ThemeMode::light);
    auto copy = makeProcessor();
    copy->setStateInformation (state.getData(), (int) state.getSize());
    pump (50);
    std::unique_ptr<AudioProcessorEditor> second (copy->createEditorAndMakeActive());
    check (copy->uiState.getProperty ("theme").toString() == "dark" && cb::theme::isDark(), "Wahl gespeichert: nächstes Öffnen dunkel");

    copy->uiState.setProperty ("theme", "light", nullptr);
    ds::Theme::get().setMode (ds::ThemeMode::light);
    pump (30);
    check (! cb::theme::isDark() && cb::colour::card == Colours::white, "zurück auf hell");
    copy->editorBeingDeleted (second.get());
    second = nullptr;
}

/** Frog: jeder Treffer ist ein neuer Schlag, auch bei schneller Folge (16 in 1 s) - kein Hängen in der Endpose;
    der Arm holt zwischen den Treffern wieder aus; Augen bleiben bei schneller Folge zu, danach wieder auf.
    Schreibt nebenbei eine Bildfolge nach snapshots/critter/frosch/folge.png. */
void testFrogStrikes()
{
    std::printf ("\nFrog: jeder Treffer ein Schlag\n");
    cb::PondScene scene;
    scene.setBounds (0, 0, 640, 360);
    double t = 10.0;
    scene.tick (t);
    int starts = 0, downAtHit = 0, upBeforeNext = 0, eyesOpenInRun = 0;
    std::vector<Image> frames;
    for (int i = 0; i < 16; ++i)
    {
        const int before = scene.strikeCount (2);
        scene.hit (2, 0.8f);
        if (i % 4 == 0) scene.hit (0, 1.0f);
        starts += scene.strikeCount (2) - before;
        scene.tick (t + 0.004);
        if (scene.strikeAmount (2) > 0.9f) ++downAtHit;
        if (i > 0 && ! scene.eyesClosed (2)) ++eyesOpenInRun;
        if (i >= 4 && i < 8)   // Bildfolge: ein 16tel in drei Momenten
            for (double f : { 0.004, 0.025, 0.05 })
            {
                scene.tick (t + f);
                Image img (Image::ARGB, 640, 360, true, SoftwareImageType());
                {
                    Graphics g (img);   // Zeichnen abschließen, bevor das Bild weitergegeben wird
                    scene.paint (g);
                }
                frames.push_back (img);
            }
        scene.tick (t + 0.0600);
        if (scene.strikeAmount (2) < 0.15f) ++upBeforeNext;
        t += 1.0 / 16.0;
    }
    check (starts == 16 && downAtHit == 16, "16 Treffer in 1 s: 16 Schlagstarts, jeder sofort auf dem Becken");
    check (upBeforeNext >= 15, "zwischen den Treffern holt der Arm wieder aus (" + String (upBeforeNext) + " von 16)");
    check (eyesOpenInRun == 0, "schnelle Folge: Augen bleiben zu");
    scene.tick (t + 1.0);
    check (! scene.eyesClosed (2) && scene.strikeAmount (2) == 0.0f, "nach der Folge: Ruhepose, Augen auf");

    // Bildfolge (4 Reihen à 3 Momente) für die Ansicht
    if (! frames.empty())
    {
        Image strip (Image::ARGB, 3 * 320, 4 * 180, true, SoftwareImageType());
        {
            Graphics g (strip);
            g.fillAll (Colours::white);
            for (size_t k = 0; k < frames.size(); ++k)
                g.drawImage (frames[k], (int) (k % 3) * 320 + 2, (int) (k / 3) * 180 + 2, 316, 176, 0, 0, 640, 360);
        }
        const File out = File::getCurrentWorkingDirectory().getChildFile ("snapshots/critter/frosch/folge.png");
        out.getParentDirectory().createDirectory();
        out.deleteFile();
        FileOutputStream stream (out);
        PNGImageFormat().writeImageToStream (strip, stream);
    }
}

/** Mikro kalibrieren: Schwellen zwischen Rauschen und Stimme, Stimmlage aus der Tonhöhe, zu leise = nichts ändern. */
void testMicCalibration()
{
    std::printf ("\nMikro kalibrieren\n");
    std::vector<float> quiet (60, -62.0f), voice (90, -18.0f), deep (40, 85.0f), mid (40, 130.0f), high (40, 260.0f);
    const auto c = cb::MicCalibration::compute (quiet, voice, mid);
    check (c.ok && c.gateDb > -62.0f && c.gateDb < -18.0f && c.beatGateDb > c.gateDb, "Schwellen liegen zwischen Rauschen und Stimme (Singen "
           + String (c.gateDb, 1) + ", Beatbox " + String (c.beatGateDb, 1) + ")");
    check (cb::MicCalibration::compute (quiet, voice, deep).range == 0 && c.range == 1
           && cb::MicCalibration::compute (quiet, voice, high).range == 2, "Stimmlage aus der Tonhöhe: tief / mittel / hoch");
    check (cb::MicCalibration::compute (quiet, voice, {}).range == -1, "ohne Tonhöhe (Beatbox) bleibt die Stimmlage");
    check (! cb::MicCalibration::compute (quiet, std::vector<float> (90, -58.0f), mid).ok, "Stimme kaum lauter als Stille: zu leise, nichts ändern");

    // Kalibrieren schickt keine Noten raus
    auto p = makeProcessor (false);
    CountingSink sink;
    p->setMidiSink (&sink);
    p->setCalibrating (true);
    const auto m = melody();
    run (*p, render (m, sr, m.back().start + m.back().duration + 0.4, false, 0.0f, -60.0f, 3));
    check (sink.notesOn.empty() && p->getCalibrationFrequency() >= 0.0f, "beim Kalibrieren gehen keine Noten raus");
    p->setCalibrating (false);
    p->setMidiSink (nullptr);
}

/** Bee (Rückmeldung 08.12.): Akkorde entstehen automatisch (Note setzen, Aufnahme), Tonart finden, Akkordtöne frei. */
void testBeeAuto()
{
    std::printf ("\nBee: Akkorde automatisch, Tonart finden\n");
    auto p = makeProcessor();
    p->setLiveAnimal (1);   // Bee: eigene Spur (Aufrufe ohne Tier gelten dem gezeigten Tier)
    setParam (*p, "root", 0.0f);
    setParam (*p, "scale", (float) hb::scales::major);
    p->setChordsFour (false);
    hb::NoteSequence empty;
    empty.bpm = 120.0;
    p->applySequence (empty);

    // Note setzen in der Bee-Roll: Akkord kommt sofort dazu (ein Undo-Schritt)
    PianoRoll roll (*p, PianoRoll::Mode::chords);
    roll.setBounds (0, 0, 900, 500);
    roll.setGrid (0.25);
    roll.refresh();
    const Point<float> at (400.0f, 260.0f);
    roll.mouseDown (mouseAt (roll, at, at));
    roll.mouseUp (mouseAt (roll, at, at));
    const auto& seq = p->getSequence();
    check (seq.notes.size() == 1 && seq.chords.size() == 1 && seq.chords[0].melody == seq.notes[0].pitch
           && std::abs (seq.chords[0].start - seq.notes[0].start) < 1.0e-9, "Bee: Note setzen erzeugt gleich ihren Akkord");
    p->getUndoManager().undo();
    check (p->getSequence().notes.empty() && p->getSequence().chords.empty(), "Undo nimmt Note und Akkord zusammen zurück");

    // Note löschen: ihr Akkord fällt weg; Note verschieben: Akkord folgt
    hb::NoteSequence two;
    two.notes = { { 69, 0.0, 1.0, 100 }, { 67, 1.0, 1.0, 100 } };
    p->setSequence (two, "test", true);
    check (p->getSequence().chords.size() == 2, "Spur mit zwei Noten: zwei Akkorde");
    auto moved = p->getSequence();
    moved.notes[1].pitch = 65;
    moved.notes.erase (moved.notes.begin());
    p->setSequence (moved, "test");
    check (p->getSequence().chords.size() == 1 && p->getSequence().chords[0].melody == 65 && p->getSequence().chords[0].root == 5,
           "Note gelöscht und verschoben: Akkorde folgen (F über F5)");

    // Aufnahme bei Bee: Akkorde gleich nach der Analyse
    p->setCountIn (false);
    const auto m = melody();
    p->startRecording (HummingbirdProcessor::recordMelodyChords);
    run (*p, render (m, sr, m.back().start + m.back().duration + 0.4, false, -20.0f, -60.0f, 5));
    p->stopRecording();
    for (int i = 0; i < 400 && p->isAnalysing(); ++i)
        pump (20);
    pump (50);
    check (! p->getSequence().notes.empty() && p->getSequence().chords.size() == p->getSequence().notes.size(),
           "Bee-Aufnahme: ein Akkord pro Note ohne Generieren (" + String ((int) p->getSequence().chords.size()) + ")");

    // Tonart finden: C-Dur-Melodie -> C-Dur (oder a-Moll) zu 100 %, übernehmen setzt die Tonart für alle
    std::vector<hb::Note> cMajor { { 60, 0, 1, 100 }, { 62, 1, 1, 100 }, { 64, 2, 1, 100 }, { 65, 3, 1, 100 }, { 67, 4, 1, 100 },
                                   { 69, 5, 1, 100 }, { 71, 6, 1, 100 }, { 72, 7, 2, 100 } };
    const auto keys = hb::sequence::suggestKeys (cMajor);
    check (! keys.empty() && keys[0].root == 0 && keys[0].scale == hb::scales::major && keys[0].fit > 0.99f,
           "Tonart finden: C-Dur-Tonleiter -> C-Dur zuerst");
    std::vector<hb::Note> gMajor { { 67, 0, 2, 100 }, { 71, 2, 1, 100 }, { 74, 3, 1, 100 }, { 66, 4, 1, 100 }, { 67, 5, 2, 100 } };
    hb::NoteSequence gSeq;
    gSeq.notes = gMajor;
    p->setSequence (gSeq, "test", true);
    const auto gKeys = hb::sequence::suggestKeys (gMajor);
    check (! gKeys.empty() && gKeys[0].root == 7, "Tonart finden: G-Melodie mit Fis -> G zuerst");
    p->applyKey (gKeys[0].root, gKeys[0].scale);
    check (p->getKeyRoot() == 7 && p->getKeyScale() == gKeys[0].scale, "übernommen: Grundton/Tonleiter für das ganze Projekt");

    // frei verschobene Akkordtöne: Name wird erkannt, eigene Töne bleiben
    check (hb::sequence::identifyChord ({ 60, 64, 67 }) == std::make_pair (0, 0) && hb::sequence::identifyChord ({ 57, 60, 64 }) == std::make_pair (9, 1)
           && hb::sequence::identifyChord ({ 62, 65, 69, 72 }) == std::make_pair (2, 6), "Akkord erkennen: C, Am, Dm7");
    auto custom = p->getSequence();
    custom.chords[0].custom = { 59, 62 };
    custom.chords[0].quality = -1;
    p->setSequence (custom, "test");
    check (p->getSequence().chords[0].pitches() == std::vector<int> { 59, 62 }, "von Hand verschobene Akkordtöne bleiben");
    MemoryBlock state;
    p->getStateInformation (state);
    auto copy = makeProcessor();
    copy->setStateInformation (state.getData(), (int) state.getSize());
    pump (50);
    check (! copy->getSequence (1).chords.empty() && copy->getSequence (1).chords[0].pitches() == std::vector<int> { 59, 62 }, "Zustand: verschobene Akkordtöne gespeichert");
}

/** Play im Edit Mode spielt nur die Spur des gezeigten Tiers (Ton und MIDI). */
void testPreviewPerAnimal()
{
    std::printf ("\nPlay je Tier\n");
    auto p = makeProcessor();
    p->previewWithVoice = false;
    hb::NoteSequence seq;
    seq.bpm = 120.0;
    seq.notes = { { 69, 0.0, 1.0, 100 }, { 67, 1.0, 1.0, 100 } };
    seq.drums = { { 36, 0.0, 0.25, 100 }, { 38, 1.0, 0.25, 100 } };
    setAllTracks (*p, seq);   // je Tier eine Spur, Bee mit Akkorden zur Melodie

    const auto playChannels = [&p] (int tracks)
    {
        std::map<int, int> count;
        CountingSink sink;
        p->setMidiSink (&sink);
        p->startPreview (0.0, tracks);
        MidiBuffer midi;
        AudioBuffer<float> buffer (2, blockSize);
        for (int pos = 0; pos < (int) (sr * 2.5); pos += blockSize)
        {
            buffer.clear();
            midi.clear();
            p->processBlock (buffer, midi);
            for (const auto m : midi)
                if (m.getMessage().isNoteOn())
                    ++count[m.getMessage().getChannel()];
        }
        p->stopPreview();
        buffer.clear(); midi.clear();
        p->processBlock (buffer, midi);
        p->setMidiSink (nullptr);
        return count;
    };

    const auto bee = playChannels (HummingbirdProcessor::previewChords);
    check (bee.size() == 1 && bee.count (2) == 1 && bee.at (2) == 6, "Play in Bee: vollständige Akkorde (je 3 Töne inkl. Melodieton) auf Kanal 2, keine Drums");
    const auto bird = playChannels (HummingbirdProcessor::previewMelody);
    check (bird.size() == 1 && bird.count (1) == 1 && bird.at (1) == 2, "Play in Hummingbird: nur die Melodie (Kanal 1)");
    const auto frog = playChannels (HummingbirdProcessor::previewDrums);
    check (frog.size() == 1 && frog.count (10) == 1 && frog.at (10) == 2, "Play in Frog: nur die Drums (Kanal 10)");
}

/** Live und Edit Mode getrennt: im Edit Mode schweigt Live (außer beim Aufnehmen), zurück in Live spielt es wieder,
    die Edit-Wiedergabe stoppt. Live und Edit klingen nie gleichzeitig. */
void testLiveEditSeparation()
{
    std::printf ("\nLive und Edit Mode getrennt\n");
    auto p = makeProcessor (false);
    const auto m = melody();
    const auto voice = render (m, sr, m.back().start + m.back().duration + 0.4, false, 0.0f, -60.0f, 3);
    const auto liveNotes = [&] ()
    {
        CountingSink sink;
        p->setMidiSink (&sink);
        run (*p, voice);
        p->setMidiSink (nullptr);
        return sink.notesOn.size();
    };

    check (liveNotes() > 0, "Live: Singen erzeugt Noten");
    p->setEditMode (true);
    check (liveNotes() == 0, "Edit Mode: Live schweigt (keine Erkennung, kein Live-MIDI)");
    p->startRecording (HummingbirdProcessor::recordMelody);
    const auto whileRecording = liveNotes();
    p->stopRecording();
    check (whileRecording > 0, "Edit Mode + Aufnahme: Live hört und spielt mit");
    p->setEditMode (false);
    check (liveNotes() > 0, "zurück in Live: Live spielt wieder");

    // über den Editor: Bearbeiten schaltet Live ab, zurück in Live stoppt die Edit-Wiedergabe
    hb::NoteSequence seq;
    seq.bpm = 120.0;
    seq.notes = { { 69, 0.0, 4.0, 100 } };
    p->setSequence (seq, "test");
    std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
    if (auto* ed = dynamic_cast<HummingbirdEditor*> (editor.get()))
    {
        for (int a = 0; a < 3; ++a)
        {
            ed->show (a, true);
            const bool inEdit = p->isEditMode();
            p->startPreview (0.0, HummingbirdProcessor::previewMelody);
            const bool started = p->isPreviewing();
            ed->show (a, false);
            {
                AudioBuffer<float> buffer (2, blockSize);
                MidiBuffer midi;
                buffer.clear();
                p->processBlock (buffer, midi);   // der Stopp wird im nächsten Audio-Block ausgeführt
            }
            check (inEdit && started && ! p->isEditMode() && ! p->isPreviewing(), "Tier " + String (a) + ": Bearbeiten = Live aus; zurück in Live = Play stoppt, Live an");
        }
        ed->show (1, true);
    }
    p->editorBeingDeleted (editor.get());
    editor = nullptr;
    check (! p->isEditMode(), "Fenster zu (Plugin im Host): Live spielt wieder");
}

/** Bee Live: gesungener Ton -> Akkordtöne als Klang und MIDI, nach App-Start, nach Live -> Edit -> Live und nach
    Tierwechsel. Bee hat einen eigenen Live-Schalter ("chords"); der Hummingbird-Schalter ("live") darf aus sein. */
void testBeeLive()
{
    std::printf ("\nBee Live: Akkorde\n");
    auto p = makeProcessor (true);
    setParam (*p, "live", 0.0f);     // Hummingbird aus (Zustand beim Nutzer)
    setParam (*p, "chords", 1.0f);   // Bee an
    setParam (*p, "scale", 1.0f);
    const auto m = melody();
    const auto voice = render (m, sr, m.back().start + m.back().duration + 0.4, false, 0.0f, -60.0f, 3);
    struct Out { size_t chordNotes = 0, melodyNotes = 0; float levelDb = -140.0f; };
    const auto sing = [&] ()
    {
        CountingSink sink;
        p->setMidiSink (&sink);
        const auto r = run (*p, voice);
        p->setMidiSink (nullptr);
        return Out { sink.notesOn[2].size(), sink.notesOn[1].size(), rmsDb (r.output, 0.3, m.back().start + m.back().duration) };
    };
    const auto good = [&] (const Out& o) { return o.chordNotes >= 2 * m.size() && o.levelDb > -60.0f; };

    // 1. App-Start mit Bee
    p->uiState.setProperty ("animal", 1, nullptr);
    p->uiState.setProperty ("recordMode", false, nullptr);
    std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
    auto* ed = dynamic_cast<HummingbirdEditor*> (editor.get());
    check (ed != nullptr && ed->getAnimal() == 1 && ! ed->isRecordMode(), "Start in Bee Live");
    auto o = sing();
    check (good (o), "nach dem Start: Akkordtöne als MIDI (" + String ((int) o.chordNotes) + ") und Klang (" + String (o.levelDb, 1) + " dB)");

    // 2. Live -> Edit -> Live
    ed->show (1, true);
    check (sing().chordNotes == 0, "im Edit Mode: Bee Live schweigt");
    ed->show (1, false);
    o = sing();
    check (good (o), "Live -> Edit -> Live: Akkordtöne als MIDI (" + String ((int) o.chordNotes) + ") und Klang");

    // 3. Hummingbird -> Bee
    ed->show (0, false);
    o = sing();
    check (o.chordNotes == 0 && o.melodyNotes == 0, "Hummingbird mit Schalter aus: still (Bee-Schalter zählt dort nicht)");
    ed->show (1, false);
    o = sing();
    check (good (o), "Hummingbird -> Bee: Akkordtöne als MIDI (" + String ((int) o.chordNotes) + ") und Klang");

    // Bee-Schalter aus: Bee schweigt
    setParam (*p, "chords", 0.0f);
    check (sing().chordNotes == 0, "Bee-Schalter aus: keine Akkorde");
    p->editorBeingDeleted (editor.get());
    editor = nullptr;
}

/** Es klingt immer nur das offene Tier: Klang, MIDI und Live-Erkennung der anderen sind stumm, egal wie ihre
    Schalter stehen (Live und Edit). */
void testOnlyShownAnimalSounds()
{
    std::printf ("\nNur das offene Tier klingt\n");
    auto p = makeProcessor (true);
    for (const char* id : { "live", "chords", "melody" })
        setParam (*p, id, 1.0f);   // alle Schalter an
    setParam (*p, "scale", 1.0f);
    hb::NoteSequence seq;
    seq.bpm = 120.0;
    seq.notes = { { 69, 0.0, 1.0, 100 }, { 67, 1.0, 1.0, 100 } };
    seq.drums = { { 36, 0.0, 0.25, 100 }, { 38, 1.0, 0.25, 100 } };
    setAllTracks (*p, seq);

    std::mt19937 rng (7);
    const auto m = melody();
    auto voice = render (m, sr, m.back().start + m.back().duration + 0.4, false, 0.0f, -60.0f, 3);
    chordbeat::addKick (voice, sr, 0.2, -12.0f, rng);
    chordbeat::addSnare (voice, sr, 1.2, -12.0f, rng);
    const int channels[3] = { 1, 2, 10 };

    struct Out { std::map<int, int> notes; float slotPeak[3] { -140.0f, -140.0f, -140.0f }; };
    const auto play = [&] (const std::vector<float>& input)
    {
        Out o;
        CountingSink sink;
        p->setMidiSink (&sink);
        AudioBuffer<float> buffer (2, blockSize);
        MidiBuffer midi;
        for (int pos = 0; pos + blockSize <= (int) input.size(); pos += blockSize)
        {
            for (int ch = 0; ch < 2; ++ch)
                buffer.copyFrom (ch, 0, input.data() + pos, blockSize);
            midi.clear();
            p->processBlock (buffer, midi);
            for (int s = 0; s < 3; ++s)
                o.slotPeak[s] = jmax (o.slotPeak[s], p->getSlotLevelDb (s));
        }
        p->setMidiSink (nullptr);
        for (auto& [ch, notes] : sink.notesOn)
            o.notes[ch] = (int) notes.size();
        return o;
    };
    const auto onlyShown = [&] (const Out& o, int a, bool needMidi)
    {
        bool ok = o.slotPeak[a] > -60.0f;
        for (int s = 0; s < 3; ++s)
            if (s != a)
                ok = ok && o.slotPeak[s] < -100.0f;
        for (auto& [ch, count] : o.notes)
            ok = ok && (ch == channels[a] || count == 0);
        return ok && (! needMidi || (o.notes.count (channels[a]) && o.notes.at (channels[a]) > 0));
    };
    const auto describe = [&] (const Out& o)
    {
        String t;
        for (int s = 0; s < 3; ++s)
            t << " " << String (o.slotPeak[s], 0);
        t << " dB, MIDI";
        for (auto& [ch, count] : o.notes)
            t << " K" << ch << ":" << count;
        return t;
    };

    std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
    auto* ed = dynamic_cast<HummingbirdEditor*> (editor.get());
    const char* names[3] = { "Hummingbird", "Bee", "Frog" };
    for (int a = 0; ed != nullptr && a < 3; ++a)
    {
        ed->show (a, false);
        const auto o = play (voice);
        check (onlyShown (o, a, true), String ("Live ") + names[a] + ": nur dessen Klang und MIDI-Kanal (" + describe (o) + ")");

        ed->show (a, true);
        p->startPreview (0.0, HummingbirdProcessor::previewAll);   // auch wenn alle Spuren laufen würden
        const auto e = play (std::vector<float> ((size_t) (sr * 2.0), 0.0f));
        p->stopPreview();
        play (std::vector<float> ((size_t) blockSize * 4, 0.0f));
        check (onlyShown (e, a, false), String ("Edit ") + names[a] + ": nur dessen Klang (" + describe (e) + ")");
    }

    // Tierwechsel mitten im Ton: nichts bleibt hängen
    if (ed != nullptr)
    {
        ed->show (0, false);
        const auto half = std::vector<float> (voice.begin(), voice.begin() + (long) (sr * 0.8));
        play (half);
        ed->show (1, false);
        play (std::vector<float> ((size_t) (sr * 0.3), 0.0f));   // Ausklang der Flöte (Release)
        const auto o = play (std::vector<float> ((size_t) (sr * 1.0), 0.0f));
        check (o.slotPeak[0] < -100.0f, "Wechsel Hummingbird -> Bee mitten im Ton: Hummingbird verstummt (" + describe (o) + ")");
    }
    p->editorBeingDeleted (editor.get());
    editor = nullptr;
}

void testEditorPages()
{
    auto p = makeProcessor();
    std::unique_ptr<AudioProcessorEditor> editor (p->createEditorAndMakeActive());
    check (editor != nullptr && editor->getWidth() >= 980, "Fenster öffnet (" + String (editor != nullptr ? editor->getWidth() : 0) + " px breit)");
    if (editor == nullptr)
        return;

    // Tier Frog wählt den Modus Beatbox, Hummingbird und Bee singen; Tier und Modus (Live/Aufnehmen) bleiben gespeichert
    p->uiState.setProperty ("animal", 2, nullptr);
    p->uiState.setProperty ("recordMode", true, nullptr);
    std::unique_ptr<AudioProcessorEditor> second;
    p->editorBeingDeleted (editor.get());
    editor = nullptr;
    second.reset (p->createEditorAndMakeActive());
    check ((int) p->params.getRawParameterValue ("mode")->load() == HummingbirdProcessor::modeBeatbox, "Frog schaltet auf Beatbox");
    if (auto* ed = dynamic_cast<HummingbirdEditor*> (second.get()))
    {
        check (ed->getAnimal() == 2 && ed->isRecordMode(), "Tier und Modus wiederhergestellt (Frog, Aufnehmen)");
        ed->show (0, true);
        check (ed->isRecordMode() && (int) p->params.getRawParameterValue ("mode")->load() == HummingbirdProcessor::modeSing,
               "Modus gilt global: Tierwechsel bleibt in Aufnehmen, Hummingbird singt");
        ed->show (1, false);
        check (! ed->isRecordMode() && (int) p->uiState.getProperty ("animal") == 1, "Bee Live");
    }
    p->editorBeingDeleted (second.get());
    second = nullptr;
    pump (30);

    // Modus, Kanäle und Drum-Noten sind App-Einstellungen: kein "*" am Preset, ein Preset setzt sie nicht zurück
    auto& presets = p->presets();
    presets.loadDefault();
    setParam (*p, "mode", (float) HummingbirdProcessor::modeSing);
    setParam (*p, "kickNote", 35.0f);
    setParam (*p, "drumChannel", 11.0f);
    check (! presets.isModified(), "Modus/Kanal/Drum-Note ändern das Preset nicht");
    presets.loadFactory (1);
    check ((int) p->params.getRawParameterValue ("kickNote")->load() == 35
           && (int) p->params.getRawParameterValue ("drumChannel")->load() == 11, "Preset laden lässt Drum-Note und Kanal");

    // Zustand von vor dem Tonart-Schalter: gewählte Tonart -> Schalter an, chromatisch -> aus
    for (const int scale : { 1, 0 })
    {
        auto old = makeProcessor();
        setParam (*old, "scale", (float) scale);
        MemoryBlock block;
        old->getStateInformation (block);
        auto xml = AudioProcessor::getXmlFromBinary (block.getData(), (int) block.getSize());
        auto* params = xml->getChildByName ("Parameters");
        for (auto* child = params->getFirstChildElement(); child != nullptr; child = child->getNextElement())
            if (child->getStringAttribute ("id") == "keyOn") { params->removeChildElement (child, true); break; }
        MemoryBlock withoutKey;
        AudioProcessor::copyXmlToBinary (*xml, withoutKey);
        auto loaded = makeProcessor();
        loaded->setStateInformation (withoutKey.getData(), (int) withoutKey.getSize());
        const bool keyOn = loaded->params.getRawParameterValue ("keyOn")->load() > 0.5f;
        check (keyOn == (scale != 0), String ("alter Zustand ohne Tonart-Schalter, Tonart ") + (scale != 0 ? "Dur -> an" : "chromatisch -> aus"));
    }
}

int main (int argc, char** argv)
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);   // bei Absturz sieht man die letzte Zeile
    ScopedJuceInitialiser_GUI gui;
    ds::Theme::get().setMode (ds::ThemeMode::light);   // Tests laufen hell, egal wie Windows steht (dunkel: eigener Test)
    std::printf ("Hummingbird HostTest\n");
    testSkinContrast (false);
    testSkinContrast (true);
    cb::theme::apply (false);
    std::printf ("\nLive mit eingebauter Kolibri-Flöte\n");

    auto p = makeProcessor();
    testLive (*p, "Flöte");
    testRecordAndAnalyse (*p);
    testPreview (*p);
    testState (*p, false);
    testCountInAndMetronome();
    testAutoCorrect();
    testAppModes();
    testCritterApp();
    testTempoPopover();
    testEditMode();
    testMicCalibration();
    testPitchFollow();
    testBeeLegato();
    testBeeFullChords();
    testBeeSlide();
    testBirdSlide();
    testFrogStrikes();
    testThemeSwitch();
    testMidiImport();
    testSeparateTracks();
    testBeeAuto();
    testPreviewPerAnimal();
    testLiveEditSeparation();
    testBeeLive();
    testOnlyShownAnimalSounds();
    testEditorPages();

    StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (String::fromUTF8 (argv[i]));

    if (! args.isEmpty())
    {
        const File file (args[0]);
        std::printf ("\nVST3-Instrument: %s\n", file.getFileName().toRawUTF8());

        PluginDescription desc;
        String error;
        const bool described = p->getInstrumentHost().describeFile (file, desc, error);
        check (described, "Plugin gefunden " + error);

        if (described)
        {
            const bool loaded = p->loadInstrument (desc, error);
            check (loaded, "geladen: " + p->getInstrumentName() + " " + error);

            if (loaded)
            {
                pump (200);
                testLive (*p, p->getInstrumentName());
                testState (*p, true);
                p->unloadInstrument();
            }
        }
    }

    p->releaseResources();
    p = nullptr;
    pump (50);

    std::printf ("\n%s (%d Fehler)\n", failures == 0 ? "ALLES OK" : "FEHLGESCHLAGEN", failures);
    return failures == 0 ? 0 : 1;
}
