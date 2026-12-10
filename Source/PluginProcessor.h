#pragma once

/*
    Hummingbird: in ein Mikrofon singen -> MIDI bzw. ein Instrument.

    Effekt-Plugin (in FL Studio auf den Mixer-Insert des Mikros): Eingang = Stimme, Ausgang = das
    geladene Instrument (Stimme optional dazu), MIDI-Ausgang = die erkannten Noten.

      Live            LiveNoteEngine -> MIDI -> gehostetes VST3-Instrument (oder eingebauter Synth)
      Aufnehmen       Stimme in den RAM (max. 5 min), danach OfflineTranscriber im Hintergrund
      Editor          NoteSequence (Message-Thread, mit Undo); Vorhören über das Instrument
      Export          MIDI-Datei / Drag & Drop (im Editor)
*/

#include <juce_audio_processors/juce_audio_processors.h>
#include "Dsp/LiveNoteEngine.h"
#include "Dsp/OfflineTranscriber.h"
#include "Dsp/ChordEngine.h"
#include "Dsp/Harmony.h"
#include "Dsp/BeatboxDetector.h"
#include "Host/MidiSink.h"
#include "Model/NoteSequence.h"
#include "Host/InstrumentHost.h"
#include "Host/BuiltInSynth.h"
#include "Host/DrumSynth.h"
#include "Presets/PbPresets.h"
#include "PbI18n.h"

class InstrumentWindow;

//==============================================================================
class HummingbirdProcessor : public juce::AudioProcessor,
                             public juce::ChangeBroadcaster,
                             private juce::Timer,
                             private pb::i18n::Listener
{
public:
    HummingbirdProcessor();
    ~HummingbirdProcessor() override;

    /** Sprache umgestellt: Host bekommt die neuen Parameter- und Programmnamen. */
    void languageChanged() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                     { return true; }

    const juce::String getName() const override         { return JucePlugin_Name; }
    bool acceptsMidi() const override                   { return true; }
    bool producesMidi() const override                  { return true; }
    bool isMidiEffect() const override                  { return false; }
    double getTailLengthSeconds() const override        { return 0.0; }

    // Programme = Standard + Werks-Presets (für den Preset-Browser des Hosts), wie im PB Kit
    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    /** Werks-Presets der Erkennung und des Klangs (Instrument und Notenspur bleiben). */
    static std::vector<pb::Preset> factoryPresets();

    /** Presets laden/speichern (Message-Thread). */
    pb::PresetManager& presets();

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    juce::AudioProcessorValueTreeState params;
    static juce::StringArray rangeNames();
    static float minFrequencyForRange (int index);

    hb::LiveNoteEngine& getLiveEngine() noexcept         { return live; }
    hb::ChordEngine& getChordEngine() noexcept           { return chordEngine; }
    hb::BeatboxDetector& getBeatbox() noexcept           { return beatbox; }

    /** Modus: 0 = Singen (Melodie und Akkorde), 1 = Beatbox. */
    enum Mode { modeSing = 0, modeBeatbox = 1 };
    static juce::StringArray modeNames();

    /** MIDI-Ausgang der App (oder nullptr). Bekommt live erzeugte Noten, nicht das Vorhören. */
    void setMidiSink (hb::MidiSink* sink) noexcept       { midiSink = sink; }

    /** Gelerntes Beatbox-Profil im Zustand ablegen (Message-Thread, nach dem Einlernen). */
    void storeBeatboxProfile();
    double getSampleRateForUi() const noexcept           { return currentSampleRate > 0.0 ? currentSampleRate : 48000.0; }
    float getOutputLevelDb() const noexcept              { return outputLevelDb; }
    /** Pegel am Mikrofon (Spitze je Block, dB), immer gemessen. */
    float getInputLevelDb() const noexcept               { return inputLevelDb; }

    /** Mikro kalibrieren (Mikro-Popover): solange an, gehen keine Noten raus; eine eigene Erkennung mit weitem
        Bereich und niedriger Schwelle liefert die gesungene Tonhöhe (getCalibrationFrequency, 0 = keine). */
    void setCalibrating (bool on) noexcept               { calibrating = on; }
    bool isCalibrating() const noexcept                  { return calibrating; }

    /** Edit Mode (Bearbeiten) offen: Live spielt nicht mit (keine Erkennung, kein Live-Klang, kein Live-MIDI),
        außer während einer Aufnahme. So klingen Live und Edit-Wiedergabe nie gleichzeitig. */
    void setEditMode (bool on) noexcept                  { editMode = on; }

    /** Welches Tier live spielt (0 Hummingbird, 1 Bee, 2 Frog; vom Editor, gespeichert als uiState "animal").
        Jedes Tier hat seinen eigenen Live-Schalter: Hummingbird und Frog "live", Bee "chords".
        Hummingbird spielt nur die Melodie, Bee Akkorde (Melodie dazu nach "melody"), Frog Beatbox. */
    void setLiveAnimal (int a) noexcept                  { liveAnimal = juce::jlimit (0, 2, a); }
    int getLiveAnimal() const noexcept                   { return liveAnimal; }
    /** Ist der Live-Schalter des gerade spielenden Tiers an? */
    bool isLiveSwitchOn() const noexcept;
    bool isEditMode() const noexcept                     { return editMode; }
    float getCalibrationFrequency() const noexcept       { return calibrationEngine.displayFrequency.load(); }

    // Host-Infos (vom Audio-Thread aktualisiert)
    double getHostBpm() const noexcept                   { return hostBpm; }
    bool hasHostTempo() const noexcept                   { return hostHasTempo; }

    //==============================================================================
    // Instrumente (Message-Thread): jedes Tier hat sein eigenes Instrument und seine eigene Lautstärke.
    // Platz 0 Hummingbird (Melodie-Kanal), 1 Bee (Akkord-Kanal), 2 Frog (Drum-Kanal). Ohne geladenes VST3 spielt das
    // eingebaute Instrument: Flöte, Waben-Pad, Teich-Kit.
    static constexpr int numSlots = 3;
    hb::InstrumentHost& getInstrumentHost() noexcept     { return instrumentHost; }
    bool loadInstrument (const juce::PluginDescription&, juce::String& error, int slot = 0);
    void unloadInstrument (int slot = 0);
    bool hasInstrument (int slot = 0) const noexcept     { return instruments[slotIndex (slot)] != nullptr; }
    juce::String getInstrumentName (int slot = 0) const;
    juce::String getInstrumentVendor (int slot = 0) const;
    /** Name des eingebauten Instruments (Flöte, Waben-Pad, Teich-Kit). */
    static juce::String builtInName (int slot);
    void showInstrumentWindow (int slot = 0);
    void closeInstrumentWindow (int slot = -1);          // -1 = alle
    bool isInstrumentWindowOpen (int slot = 0) const noexcept { return instrumentWindows[slotIndex (slot)] != nullptr; }
    /** Lautstärke-Parameter des Platzes ("volume", "chordVolume", "drumVolume"). */
    static const char* volumeParamId (int slot);
    /** Ausgangspegel je Platz (dB, Anzeige). */
    float getSlotLevelDb (int slot) const noexcept       { return slotLevelDb[(size_t) slotIndex (slot)].load(); }
    /** Instrument eines Platzes kurz anspielen (Klick auf ein Drum-Pad, Vorhören eines Akkords). */
    void playNotes (int slot, const std::vector<int>& notes, int velocity = 100, double seconds = 0.35);

    //==============================================================================
    // Aufnahme + Analyse (Message-Thread)
    static constexpr double maxRecordSeconds = 300.0;

    // Tempo, Taktart, Vorzähler, Metronom (Message-Thread schreibt, Audio-Thread liest; gespeichert in uiState)
    void setUserBpm (double bpm);
    double getUserBpm() const noexcept                   { return userBpm; }
    /** Tempo für die Aufnahme: vom Projekt (Host), sonst das eigene (getippt/eingegeben). */
    double getRecordTempo() const noexcept               { return hostHasTempo ? hostBpm.load() : userBpm.load(); }
    void setTimeSignature (int numerator, int denominator);
    /** Taktart: vom Projekt, wenn der Host eine meldet, sonst die eigene. */
    std::pair<int, int> getTimeSignature() const noexcept;
    bool hasHostTimeSignature() const noexcept           { return hostSigNumerator.load() > 0; }
    void setCountIn (bool on);
    bool getCountIn() const noexcept                     { return countInEnabled; }
    void setMetronome (bool on);
    bool getMetronome() const noexcept                   { return metronomeEnabled; }
    /** Nach der Analyse schiefe Töne auf die Tonart rücken. */
    void setAutoCorrect (bool on);
    bool getAutoCorrect() const noexcept                 { return autoCorrectEnabled; }

    /** Vorzähler läuft (Aufnahme ist gestartet, nimmt aber noch nicht auf). */
    bool isCountingIn() const noexcept                   { return recording && countingIn; }
    /** Schläge bis zum Aufnahmebeginn (für die Anzeige). */
    float getCountInBeatsLeft() const noexcept           { return countInBeatsLeft; }

    /** Was die Aufnahme liefert: Melodie (Hummingbird, Bee) oder Drums (Frog, Beatbox-Erkennung über die Aufnahme). */
    enum RecordTarget { recordMelody = 0, recordDrums = 1, recordMelodyChords = 2 };   // 2 = Bee: Akkorde gleich dazu
    void startRecording (int target = recordMelody);
    int getRecordTarget() const noexcept                 { return recordTarget; }
    void stopRecording();
    bool isRecording() const noexcept                    { return recording; }
    double getRecordingSeconds() const noexcept;
    bool hasRecording() const noexcept                   { return ! recordedAudio.empty(); }
    double getRecordedSeconds() const noexcept;

    void analyseRecording();

    /** Beispiel-Spur für Bildschirmfotos (HB_DEMO): 0 Melodie (Hummingbird), 1 Melodie mit Akkorden (Bee), 2 Drums (Frog). */
    void loadDemo (int animal = 0);
    bool isAnalysing() const noexcept                    { return analysing; }
    float getAnalysisProgress() const noexcept           { return analysisProgress; }
    juce::String getAnalysisInfo() const                 { return analysisInfo; }

    hb::TranscribeSettings analysisSettings;

    /** Tonhöhenkurve der letzten Analyse, in Schlägen (für den Editor). */
    struct CurvePoint { double beat; float midi; };
    const std::vector<CurvePoint>& getCurve() const noexcept { return curve; }

    //==============================================================================
    // Notenspur (Message-Thread)
    /** Jedes Tier hat seine eigene Spur (0 Hummingbird: Melodie, 1 Bee: Melodie + Akkorde, 2 Frog: Drums) mit eigenem
        Undo. animal -1 = das gezeigte Tier (setLiveAnimal). Verbindung nur per Ziehen (MIDI-Import kopiert). */
    const hb::NoteSequence& getSequence (int animal = -1) const noexcept { return sequences[(size_t) track (animal)]; }
    /** Neue Spur mit Undo. Gibt es Akkorde zur Melodie (oder followMelody, Bee), folgt die Akkordspur den Noten
        (hb::sequence::syncChords): gesetzte Noten bekommen sofort ihren Akkord, gelöschte verlieren ihn. */
    void setSequence (const hb::NoteSequence&, const juce::String& actionName, bool followMelody = false, int animal = -1);

    /** Tonart auf das ganze Projekt übernehmen (Tonart finden): Grundton/Tonleiter setzen, Noten einrasten,
        Akkorde neu, deren Melodie sich ändert oder die nicht mehr passen (von Hand verschobene bleiben). */
    void applyKey (int root, int scale);

    /** MIDI in die Spur eines Tiers einfügen (0 Melodie, 1 Akkorde, 2 Drums) ab Schlag atBeat, auf das Raster grid
        gerundet; ersetzt dort die Spur des Tiers. Ein Undo-Schritt. False, wenn nichts übernommen wurde. */
    bool importMidi (const juce::File&, int animal, double atBeat, double grid);
    bool importMidi (const juce::MidiFile&, int animal, double atBeat, double grid);
    juce::UndoManager& getUndoManager (int animal = -1) noexcept { return undoManagers[(size_t) track (animal)]; }
    /** Spur eines Tiers: animal 0..2, -1 = gezeigtes Tier. */
    int track (int animal) const noexcept                { return juce::jlimit (0, 2, animal < 0 ? liveAnimal.load() : animal); }

    /** Ohne Undo (vom Undo selbst und beim Laden benutzt). */
    void applySequence (const hb::NoteSequence&, int animal = -1);

    /** Akkordspur aus der Melodie (HANDOFF §7.4): ein Akkord pro gesungener Note, Töne unter der Melodie,
        3 oder 4 Töne inklusive Melodie (Parameter "chordType"). Mit Undo. */
    void generateChords();
    /** 3 oder 4 Töne (Bee: live und Akkordspur gemeinsam). */
    bool getChordsFour() const noexcept;
    /** Die sieben Stufenakkorde der gemeinsamen Tonart (Grundton/Tonleiter aller Tiere). */
    std::array<hb::harmony::DegreeChord, 7> degreeChordsForKey() const
    {
        return hb::harmony::degreeChords ((int) rootParam->load(), (int) scaleParam->load());
    }
    int getKeyRoot() const noexcept                      { return (int) rootParam->load(); }
    int getKeyScale() const noexcept                     { return (int) scaleParam->load(); }
    void setChordsFour (bool four);
    std::vector<hb::ChordEvent> chordsForMelody (const std::vector<hb::Note>&) const;

    //==============================================================================
    // Vorhören (Message-Thread)
    /** Welche Spuren das Vorhören spielt: Play eines Tiers spielt nur dessen Spur (Ton und MIDI). */
    enum PreviewTracks { previewMelody = 1, previewChords = 2, previewDrums = 4, previewAll = 7 };
    void startPreview (double fromBeat, int tracks = previewAll);
    int getPreviewTracks() const noexcept                { return previewTracks; }
    void stopPreview();
    bool isPreviewing() const noexcept                   { return previewPlaying; }
    double getPreviewBeat() const noexcept;
    std::atomic<bool> previewWithVoice { true };
private:
    int previewTracks = previewAll;
    int recordedTarget = recordMelody;   // wozu die letzte Aufnahme gehört (Stimme nur beim passenden Tier)
    std::atomic<bool> voiceInPreview { false };
public:

    /** Editor-Zustand, der mit dem Projekt gespeichert wird. */
    juce::ValueTree uiState { "Ui" };

private:
    std::unique_ptr<pb::PresetManager> presetManager;

    void timerCallback() override;
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameters();
    hb::LiveSettings readLiveSettings() const noexcept;
    static void migrateParameters (juce::ValueTree& parameterTree);
    hb::ChordEngineSettings readChordSettings() const noexcept;
    hb::BeatboxSettings readBeatboxSettings() const noexcept;
    void configureInstrumentBuses (juce::AudioPluginInstance&);
    void prepareInstrumentBuffer();
    void restoreInstrument (const juce::XmlElement&, int slot);
    void rebuildPreviewSchedule (double fromBeat);
    void renderPreview (juce::MidiBuffer& out, int numSamples, float* voiceOut);
    void renderClicks (float* out, int numSamples, double startBeat, double samplesPerQuarter, double beatLength, double barLength,
                       double stopBeat);
    void loadRecordSettings();
    void finishAnalysis (hb::TranscribeResult, double bpm, double offsetBeats, double seconds);

    // --- Audio ---
    double currentSampleRate = 0.0;
    int currentBlockSize = 512;
    juce::AudioBuffer<float> monoBuffer, voiceBuffer;
    juce::MidiBuffer generatedMidi, instrumentMidi;
    hb::LiveNoteEngine live;
    hb::BuiltInSynth builtInSynth;
    hb::ChordEngine chordEngine;
    hb::BeatboxDetector beatbox;
    juce::MidiBuffer liveMidi, externalMidi, previewMidi, sinkMidi, scratchMidi;
    int soundingAnimal = -1;   // Audio-Thread: Tier des letzten Blocks (Wechsel -> alles aus)
    std::atomic<hb::MidiSink*> midiSink { nullptr };
    bool liveWasOn = false, beatWasOn = false, monitorWasOn = false;
    std::atomic<float> outputLevelDb { -140.0f }, inputLevelDb { -140.0f };
    std::atomic<bool> calibrating { false }, editMode { false };
    std::atomic<int> liveAnimal { 0 };
    hb::LiveNoteEngine calibrationEngine;
    juce::MidiBuffer calibrationMidi;
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<bool> hostHasTempo { false };

    std::atomic<float>* liveParam = nullptr;
    std::atomic<float>* rangeParam = nullptr;
    std::atomic<float>* gateParam = nullptr;
    std::atomic<float>* stabilityParam = nullptr;
    std::atomic<float>* bendParam = nullptr;
    std::atomic<float>* dynamicParam = nullptr;
    std::atomic<float>* octaveParam = nullptr;
    std::atomic<float>* rootParam = nullptr;
    std::atomic<float>* scaleParam = nullptr;
    std::atomic<float>* volumeParam = nullptr;
    std::atomic<float>* chordVolumeParam = nullptr;
    std::atomic<float>* drumVolumeParam = nullptr;
    std::atomic<float>* dryParam = nullptr;
    std::atomic<float>* modeParam = nullptr;
    std::atomic<float>* melodyParam = nullptr;
    std::atomic<float>* chordsParam = nullptr;
    std::atomic<float>* chordTypeParam = nullptr;
    std::atomic<float>* voicingParam = nullptr;
    std::atomic<float>* chordOctaveParam = nullptr;
    std::atomic<float>* chordBassParam = nullptr;
    std::atomic<float>* chordReactParam = nullptr;
    std::atomic<float>* monitorParam = nullptr;
    std::atomic<float>* beatGateParam = nullptr;
    std::atomic<float>* beatDynamicParam = nullptr;
    std::atomic<float>* kickNoteParam = nullptr;
    std::atomic<float>* snareNoteParam = nullptr;
    std::atomic<float>* hatNoteParam = nullptr;
    std::atomic<float>* melodyChannelParam = nullptr;
    std::atomic<float>* chordChannelParam = nullptr;
    std::atomic<float>* drumChannelParam = nullptr;
    std::atomic<float>* keyOnParam = nullptr;
    std::atomic<float>* retuneParam = nullptr;
    float smoothedDry = 0.0f;
    std::array<float, numSlots> smoothedVolume { 1.0f, 1.0f, 1.0f };
    std::array<std::atomic<float>, numSlots> slotLevelDb {};

    // --- Instrumente ---
    static int slotIndex (int slot) noexcept             { return juce::jlimit (0, numSlots - 1, slot); }
    hb::InstrumentHost instrumentHost;
    juce::CriticalSection instrumentLock;
    std::array<std::unique_ptr<juce::AudioPluginInstance>, numSlots> instruments;
    std::array<std::unique_ptr<InstrumentWindow>, numSlots> instrumentWindows;
    std::array<juce::AudioBuffer<float>, numSlots> slotBuffers;
    std::array<juce::MidiBuffer, numSlots> slotMidi;
    hb::BuiltInSynth builtInPad { true };
    hb::DrumSynth builtInKit;
    juce::MidiBuffer manualMidi;            // playNotes (Message-Thread schreibt unter manualLock)
    juce::SpinLock manualLock;
    struct ManualOff { int slot, channel, note; juce::uint32 at; };
    std::vector<ManualOff> manualOffs;      // Message-Thread
    int recordTarget = recordMelody;
    void finishDrumAnalysis (std::vector<hb::Note> drums, double seconds);
    int slotForChannel (int channel) const noexcept;
    int channelForSlot (int slot) const noexcept;

    // --- Aufnahme ---
    juce::SpinLock recordLock;
    std::vector<float> recordBuffer;
    std::atomic<int> recordLength { 0 };
    std::atomic<bool> recording { false };
    bool recordPositionCaptured = false;     // Audio-Thread
    double recordStartOffsetBeats = 0.0;      // Audio-Thread schreibt, Message-Thread liest nach dem Stopp
    double recordBpm = 120.0;

    // Tempo/Takt/Vorzähler/Metronom
    std::atomic<double> userBpm { 120.0 };
    std::atomic<int> sigNumerator { 4 }, sigDenominator { 4 }, hostSigNumerator { 0 }, hostSigDenominator { 4 };
    std::atomic<bool> countInEnabled { true }, metronomeEnabled { false }, autoCorrectEnabled { false };
    std::atomic<bool> countingIn { false }, recordJustStarted { false };
    std::atomic<float> countInBeatsLeft { 0.0f };
    bool recordClockFromHost = false;       // Audio-Thread
    double ownBeat = 0.0, countInEndPpq = 0.0;
    // Klick des Metronoms
    int clickSamplesLeft = 0;
    double clickPhase = 0.0, clickIncrement = 0.0;
    float clickGain = 0.0f, clickDecay = 0.999f;
    std::vector<float> clickBuffer;
    double recordSampleRate = 48000.0;

    std::vector<float> recordedAudio;        // Message-Thread (Audio-Thread liest nur beim Vorhören unter previewLock)
    double recordedSampleRate = 48000.0;

    std::atomic<bool> analysing { false };
    std::atomic<float> analysisProgress { 0.0f };
    juce::String analysisInfo;
    juce::ThreadPool analysisPool { juce::ThreadPoolOptions{}.withNumberOfThreads (1).withThreadName ("Hummingbird Analyse") };
    std::vector<CurvePoint> curve;

    // --- Notenspur ---
    std::array<hb::NoteSequence, 3> sequences;    // je Tier eine eigene Spur
    std::array<juce::UndoManager, 3> undoManagers;
    mutable juce::CriticalSection sequenceLock;   // für getStateInformation von fremden Threads

    // --- Vorhören ---
    struct ScheduledEvent { juce::int64 sample; juce::MidiMessage message; };
    juce::SpinLock previewLock;
    std::vector<ScheduledEvent> schedule;
    size_t scheduleIndex = 0;
    juce::int64 previewPosition = 0, previewEnd = 0, voiceOffsetSamples = 0;
    std::atomic<bool> previewPlaying { false }, previewStopRequested { false }, previewFlush { false };
    std::atomic<bool> recordingFull { false }, cancelAnalysis { false };
    std::array<juce::String, numSlots> instrumentErrors;
public:
    juce::String getInstrumentError (int slot = 0) const { return instrumentErrors[(size_t) slotIndex (slot)]; }
private:
    std::atomic<double> previewBeat { 0.0 };
    double previewBpm = 120.0;
    bool previewNotes[128] {}, previewChordNotes[128] {}, previewDrumNotes[128] {};
    int previewChannels[3] { 1, 2, 10 };

    JUCE_DECLARE_WEAK_REFERENCEABLE (HummingbirdProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HummingbirdProcessor)
};
