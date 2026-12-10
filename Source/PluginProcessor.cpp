#include "PluginProcessor.h"
#include "Model/MidiImport.h"
#include "PluginEditor.h"
#include "Ui/InstrumentWindow.h"

using namespace juce;

namespace
{
    // Mehrsprachig (wie PB Kit pb::Translated / choiceParam): Name, Einheit und Auswahl-Einträge sind Schlüssel
    // des Wörterbuchs; IDs, Bereiche und gespeicherte Indizes bleiben unverändert.
    template <typename Base>
    struct Translated : Base
    {
        using Base::Base;
        String getName (int maximumStringLength) const override  { return pb::tr (this->name).substring (0, maximumStringLength); }
        String getLabel() const override                         { return pb::tr (this->label); }
    };

    std::unique_ptr<AudioParameterChoice> choiceParam (const String& id, const String& nameKey, const StringArray& choices, int def)
    {
        return std::make_unique<Translated<AudioParameterChoice>> (
            ParameterID { id, 1 }, nameKey, choices, def,
            AudioParameterChoiceAttributes()
                .withStringFromValueFunction ([choices] (int index, int maximumLength)
                {
                    const auto text = pb::tr (choices[index]);
                    return maximumLength > 0 ? text.substring (0, maximumLength) : text;
                })
                .withValueFromStringFunction ([choices] (const String& text)
                {
                    const auto t = text.trim();
                    for (int i = 0; i < choices.size(); ++i)
                        if (t.equalsIgnoreCase (choices[i])
                            || t.equalsIgnoreCase (pb::i18n::lookup (choices[i], pb::Language::english))
                            || t.equalsIgnoreCase (pb::i18n::lookup (choices[i], pb::Language::german)))
                            return i;
                    return jlimit (0, choices.size() - 1, t.getIntValue());
                }));
    }

    constexpr int maxScheduledEvents = 40000;

    struct SequenceChange : UndoableAction
    {
        SequenceChange (HummingbirdProcessor& p, int a, hb::NoteSequence b, hb::NoteSequence n)
            : processor (p), animal (a), before (std::move (b)), after (std::move (n)) {}

        bool perform() override { processor.applySequence (after, animal); return true; }
        bool undo() override    { processor.applySequence (before, animal); return true; }
        int getSizeInUnits() override { return (int) (before.notes.size() + after.notes.size()) + 1; }

        HummingbirdProcessor& processor;
        int animal;
        hb::NoteSequence before, after;
    };
}

//==============================================================================
HummingbirdProcessor::HummingbirdProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput (pb::tr ("hb.bus.voice"), AudioChannelSet::stereo(), true)
                          .withOutput ("Instrument", AudioChannelSet::stereo(), true)),
      params (*this, nullptr, "Parameters", createParameters())
{
    liveParam = params.getRawParameterValue ("live");
    rangeParam = params.getRawParameterValue ("range");
    gateParam = params.getRawParameterValue ("gate");
    stabilityParam = params.getRawParameterValue ("stability");
    bendParam = params.getRawParameterValue ("bend");
    dynamicParam = params.getRawParameterValue ("dynamic");
    octaveParam = params.getRawParameterValue ("octave");
    rootParam = params.getRawParameterValue ("root");
    scaleParam = params.getRawParameterValue ("scale");
    volumeParam = params.getRawParameterValue ("volume");
    chordVolumeParam = params.getRawParameterValue ("chordVolume");
    drumVolumeParam = params.getRawParameterValue ("drumVolume");
    dryParam = params.getRawParameterValue ("dry");
    modeParam = params.getRawParameterValue ("mode");
    melodyParam = params.getRawParameterValue ("melody");
    chordsParam = params.getRawParameterValue ("chords");
    chordTypeParam = params.getRawParameterValue ("chordType");
    voicingParam = params.getRawParameterValue ("voicing");
    chordOctaveParam = params.getRawParameterValue ("chordOctave");
    chordBassParam = params.getRawParameterValue ("chordBass");
    chordReactParam = params.getRawParameterValue ("chordReact");
    monitorParam = params.getRawParameterValue ("monitor");
    beatGateParam = params.getRawParameterValue ("beatGate");
    beatDynamicParam = params.getRawParameterValue ("beatDynamic");
    kickNoteParam = params.getRawParameterValue ("kickNote");
    snareNoteParam = params.getRawParameterValue ("snareNote");
    hatNoteParam = params.getRawParameterValue ("hatNote");
    melodyChannelParam = params.getRawParameterValue ("melodyChannel");
    chordChannelParam = params.getRawParameterValue ("chordChannel");
    drumChannelParam = params.getRawParameterValue ("drumChannel");
    keyOnParam = params.getRawParameterValue ("keyOn");
    retuneParam = params.getRawParameterValue ("retune");

    schedule.reserve (maxScheduledEvents);
    manualMidi.ensureSize (1024);
    loadRecordSettings();
    startTimerHz (10);
}

void HummingbirdProcessor::languageChanged()
{
    updateHostDisplay (ChangeDetails().withParameterInfoChanged (true).withProgramChanged (true));
    sendChangeMessage();
}

HummingbirdProcessor::~HummingbirdProcessor()
{
    stopTimer();
    cancelAnalysis = true;
    analysisPool.removeAllJobs (true, 10000);
    closeInstrumentWindow();

    const ScopedLock sl (instrumentLock);
    for (auto& inst : instruments)
        inst.reset();
}

StringArray HummingbirdProcessor::rangeNames()
{
    return { "choice.range.low", "choice.range.mid", "choice.range.high" };   // Schlüssel, Reihenfolge = gespeicherter Index
}

StringArray HummingbirdProcessor::modeNames()
{
    return { "choice.mode.sing", "choice.mode.beatbox" };   // Schlüssel, Reihenfolge = gespeicherter Index
}

float HummingbirdProcessor::minFrequencyForRange (int index)
{
    return index <= 0 ? 55.0f : index == 1 ? 80.0f : 150.0f;
}

AudioProcessorValueTreeState::ParameterLayout HummingbirdProcessor::createParameters()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    StringArray roots, scaleNames;
    for (int i = 0; i < 12; ++i) roots.add (i == 11 ? String ("choice.root.b") : String::fromUTF8 (hb::scales::rootNames()[i]));   // B / H
    for (int i = 0; i < hb::scales::numTypes; ++i) scaleNames.add (String::fromUTF8 (hb::scales::typeNames()[i]));

    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "live", 1 }, "param.live", true));
    layout.add (choiceParam ("range", "param.range", rangeNames(), 1));
    layout.add (std::make_unique<Translated<AudioParameterFloat>> (ParameterID { "gate", 1 }, "param.gate",
                                                       NormalisableRange<float> (-70.0f, -20.0f, 0.5f), -45.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<Translated<AudioParameterFloat>> (ParameterID { "stability", 1 }, "param.stability",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f,
                                                       AudioParameterFloatAttributes().withLabel ("%")));
    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "bend", 1 }, "param.bend", false));
    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "dynamic", 1 }, "param.dynamic", true));
    layout.add (std::make_unique<Translated<AudioParameterInt>> (ParameterID { "octave", 1 }, "param.octave", -3, 3, 0));
    layout.add (choiceParam ("root", "param.root", roots, 0));
    layout.add (choiceParam ("scale", "param.scale", scaleNames, 0));
    layout.add (std::make_unique<Translated<AudioParameterFloat>> (ParameterID { "volume", 1 }, "param.volume",
                                                       NormalisableRange<float> (-36.0f, 6.0f, 0.1f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<Translated<AudioParameterFloat>> (ParameterID { "dry", 1 }, "param.dry",
                                                       NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("%")));

    // --- App: Modus, Akkorde, Beatbox, MIDI-Kanäle (hinten angehängt, alte Zustände laden weiter) ---
    StringArray chordTypes, voicings;
    for (int i = 0; i < hb::chords::numTypes; ++i)    chordTypes.add (hb::chords::typeNames()[i]);
    for (int i = 0; i < hb::chords::numVoicings; ++i) voicings.add (hb::chords::voicingNames()[i]);

    layout.add (choiceParam ("mode", "param.mode", modeNames(), modeSing));
    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "melody", 1 }, "param.melody", true));
    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "chords", 1 }, "param.chords", false));
    layout.add (choiceParam ("chordType", "param.chordType", chordTypes, hb::chords::diatonicTriad));
    layout.add (choiceParam ("voicing", "param.voicing", voicings, hb::chords::melodyOnTop));
    layout.add (std::make_unique<Translated<AudioParameterInt>> (ParameterID { "chordOctave", 1 }, "param.chordOctave", -2, 1, 0));
    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "chordBass", 1 }, "param.chordBass", false));
    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "monitor", 1 }, "param.monitor", false));
    layout.add (std::make_unique<Translated<AudioParameterFloat>> (ParameterID { "beatGate", 1 }, "param.beatGate",
                                                       NormalisableRange<float> (-70.0f, -15.0f, 0.5f), -40.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "beatDynamic", 1 }, "param.beatDynamic", true));
    layout.add (std::make_unique<Translated<AudioParameterInt>> (ParameterID { "kickNote", 1 }, "param.kickNote", 0, 127, 36));
    layout.add (std::make_unique<Translated<AudioParameterInt>> (ParameterID { "snareNote", 1 }, "param.snareNote", 0, 127, 38));
    layout.add (std::make_unique<Translated<AudioParameterInt>> (ParameterID { "hatNote", 1 }, "param.hatNote", 0, 127, 42));
    layout.add (std::make_unique<Translated<AudioParameterInt>> (ParameterID { "melodyChannel", 1 }, "param.melodyChannel", 1, 16, 1));
    layout.add (std::make_unique<Translated<AudioParameterInt>> (ParameterID { "chordChannel", 1 }, "param.chordChannel", 1, 16, 2));
    layout.add (std::make_unique<Translated<AudioParameterInt>> (ParameterID { "drumChannel", 1 }, "param.drumChannel", 1, 16, 10));

    // Tonart als Schalter (an = einrasten wie Auto-Tune) und Retune Speed (nur mit Tonart). Standard aus; alte Zustände
    // ohne den Schalter bekommen ihn in setStateInformation passend zur gespeicherten Tonart (gewählt = eingerastet).
    layout.add (std::make_unique<Translated<AudioParameterBool>> (ParameterID { "keyOn", 1 }, "param.keyOn", false));
    layout.add (std::make_unique<Translated<AudioParameterFloat>> (ParameterID { "retune", 1 }, "param.retune",
                                                       NormalisableRange<float> (0.0f, 500.0f, 1.0f, 0.5f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("ms")));

    // Critter Band: jedes Tier hat seine eigene Lautstärke ("volume" = Hummingbird)
    layout.add (std::make_unique<Translated<AudioParameterFloat>> (ParameterID { "chordVolume", 1 }, "param.chordVolume",
                                                       NormalisableRange<float> (-36.0f, 6.0f, 0.1f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    layout.add (std::make_unique<Translated<AudioParameterFloat>> (ParameterID { "drumVolume", 1 }, "param.drumVolume",
                                                       NormalisableRange<float> (-36.0f, 6.0f, 0.1f), 0.0f,
                                                       AudioParameterFloatAttributes().withLabel ("dB")));
    // Bee: Reaktion der Akkorde beim Gleiten (schnell / mittel / ruhig = 40 / 90 / 160 ms Landezeit)
    layout.add (choiceParam ("chordReact", "param.chordReact",
                             { "choice.react.fast", "choice.react.medium", "choice.react.calm" }, 1));
    return layout;
}

//==============================================================================
// Presets: nur Erkennung und Klang. Instrument, Notenspur und Fenster bleiben, wie sie sind.
// Stimmlage 0 = Tief / 1 = Mittel / 2 = Hoch, Tonart 0 = Chromatisch, 1 = Dur, 2 = Moll, 3 = Dur-Pentatonik,
// 4 = Moll-Pentatonik, Grundton 0 = C. Ruhe und Stimme in Prozent (0..100), Empfindlichkeit in dB.

std::vector<pb::Preset> HummingbirdProcessor::factoryPresets()
{
    return {
        { "Stimme", "Summen sanft",              { { "gate", -50 }, { "stability", 70 } } },
        { "Stimme", "Tiefe Stimme",              { { "range", 0 }, { "stability", 60 } } },
        { "Stimme", "Hohe Stimme",               { { "range", 2 }, { "stability", 55 } } },
        { "Stimme", "Pfeifen",                   { { "range", 2 }, { "gate", -40 }, { "stability", 80 }, { "octave", -1 } } },

        { "Spielweise", "Melodie ruhig",         { { "stability", 85 }, { "dynamic", 0 } } },
        { "Spielweise", "Lead mit Pitch-Bend",   { { "bend", 1 }, { "stability", 40 } } },
        { "Spielweise", "Bassline aus Gesang",   { { "range", 0 }, { "octave", -2 }, { "stability", 75 }, { "dynamic", 0 } } },

        { "Tonart", "C-Dur gerade gerückt",      { { "keyOn", 1 }, { "scale", 1 }, { "stability", 65 } } },
        { "Tonart", "Pentatonik sicher",         { { "keyOn", 1 }, { "scale", 3 }, { "stability", 70 } } },
        { "Tonart", "Weich einrasten",           { { "keyOn", 1 }, { "scale", 1 }, { "retune", 60 }, { "stability", 60 } } },

        { "Mix", "Stimme dazu",                  { { "dry", 40 } } },
        { "Mix", "Live-Begleitung",              { { "dry", 70 }, { "volume", -6 }, { "bend", 1 } } },

        { "Umgebung", "Leiser Raum",             { { "gate", -62 }, { "stability", 60 } } },
        { "Umgebung", "Laute Bühne",             { { "gate", -30 }, { "stability", 70 } } },
    };
}

pb::PresetManager& HummingbirdProcessor::presets()
{
    if (presetManager == nullptr)
    {
        presetManager = std::make_unique<pb::PresetManager> (params, factoryPresets(), "PB Hummingbird");
        // App-Einstellungen gehören nicht ins Preset (ein Preset lädt keinen anderen Modus, keine anderen Kanäle)
        presetManager->ignoredParameters.addArray ({ "mode", "monitor", "kickNote", "snareNote", "hatNote",
                                                     "melodyChannel", "chordChannel", "drumChannel",
                                                     "chordVolume", "drumVolume" });
        presetManager->migrate = [] (ValueTree& tree) { migrateParameters (tree); };
        presetManager->stateRestored();
    }
    return *presetManager;
}

int HummingbirdProcessor::getNumPrograms()
{
    return 1 + (int) presets().getFactoryPresets().size();
}

int HummingbirdProcessor::getCurrentProgram()
{
    auto& p = presets();
    if (p.currentIsUser())
        return 0;
    const auto& list = p.getFactoryPresets();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].name == p.getCurrentName() && list[i].category == p.getCurrentCategory())
            return (int) i + 1;
    return 0;
}

void HummingbirdProcessor::setCurrentProgram (int index)
{
    // Gleiches Programm nicht neu laden: manche Hosts melden es nach dem Laden eines Projekts noch einmal
    if (index == getCurrentProgram() && ! presets().currentIsUser())
        return;
    if (index <= 0) presets().loadDefault();
    else            presets().loadFactory (index - 1);
}

const String HummingbirdProcessor::getProgramName (int index)
{
    if (index <= 0)
        return pb::tr ("Standard");
    const auto& list = presets().getFactoryPresets();
    if (! isPositiveAndBelow (index - 1, (int) list.size()))
        return {};
    const auto& p = list[(size_t) index - 1];
    return p.category.isNotEmpty() ? pb::tr (p.category) + " - " + pb::tr (p.name) : pb::tr (p.name);
}

hb::LiveSettings HummingbirdProcessor::readLiveSettings() const noexcept
{
    hb::LiveSettings s;
    s.minFrequency = minFrequencyForRange ((int) rangeParam->load());
    s.gateDb = gateParam->load();
    s.stability = stabilityParam->load() / 100.0f;
    s.pitchBend = bendParam->load() > 0.5f;
    s.dynamicVelocity = dynamicParam->load() > 0.5f;
    s.octave = (int) std::lround (octaveParam->load());
    s.root = (int) rootParam->load();
    s.scale = keyOnParam->load() > 0.5f ? (int) scaleParam->load() : hb::scales::chromatic;
    s.retuneMs = retuneParam->load();
    return s;
}

void HummingbirdProcessor::migrateParameters (ValueTree& tree)
{
    // Zustand/Preset von vor dem Tonart-Schalter: eine gewählte Tonart (nicht chromatisch) hat eingerastet
    if (! tree.getChildWithProperty ("id", "keyOn").isValid())
    {
        const auto scale = tree.getChildWithProperty ("id", "scale");
        ValueTree key ("PARAM");
        key.setProperty ("id", "keyOn", nullptr);
        key.setProperty ("value", scale.isValid() && (float) scale.getProperty ("value", 0.0f) > 0.5f ? 1.0f : 0.0f, nullptr);
        tree.appendChild (key, nullptr);
    }
}

hb::ChordEngineSettings HummingbirdProcessor::readChordSettings() const noexcept
{
    hb::ChordEngineSettings s;
    // Hummingbird: nur die Melodie. Bee: Akkorde, die Melodie dazu nach Schalter "melody".
    const bool bee = liveAnimal.load() == 1;
    s.chords = bee;
    s.melody = ! bee || melodyParam->load() > 0.5f;
    s.melodyWaits = ! bee;   // Hummingbird: die Melodie selbst wartet beim Gleiten auf die Landung
    s.chordChannel = (int) std::lround (chordChannelParam->load());
    // Bees Melodiestimme klingt über Bees eigenen Klang (Akkord-Kanal), nie über das Hummingbird-Instrument
    s.melodyChannel = bee ? s.chordChannel : (int) std::lround (melodyChannelParam->load());
    // Live nur leitereigen: Stufenakkord mit 3 oder 4 Tönen (ältere Zustände mit festem Typ -> 3 Töne)
    s.chord.type = (int) chordTypeParam->load() == hb::chords::diatonicSeventh ? hb::chords::diatonicSeventh : hb::chords::diatonicTriad;
    s.chord.voicing = (int) voicingParam->load();
    s.chord.octave = (int) std::lround (chordOctaveParam->load());
    s.chord.bass = chordBassParam->load() > 0.5f;
    {
        static constexpr double holdMs[] = { 40.0, 90.0, 160.0 };
        const int react = juce::jlimit (0, 2, (int) std::lround (chordReactParam->load()));
        s.slideHoldSamples = (int) std::lround (holdMs[react] * 0.001 * (currentSampleRate > 0.0 ? currentSampleRate : 48000.0));
    }
    s.chord.root = (int) rootParam->load();
    s.chord.scale = keyOnParam->load() > 0.5f ? (int) scaleParam->load() : hb::scales::chromatic;   // aus: Dur des Grundtons
    return s;
}

bool HummingbirdProcessor::isLiveSwitchOn() const noexcept
{
    return (liveAnimal.load() == 1 ? chordsParam : liveParam)->load() > 0.5f;   // Bee: eigener Schalter
}

hb::BeatboxSettings HummingbirdProcessor::readBeatboxSettings() const noexcept
{
    hb::BeatboxSettings s;
    s.gateDb = beatGateParam->load();
    s.dynamicVelocity = beatDynamicParam->load() > 0.5f;
    s.channel = (int) std::lround (drumChannelParam->load());
    s.notes = { (int) std::lround (kickNoteParam->load()), (int) std::lround (snareNoteParam->load()), (int) std::lround (hatNoteParam->load()) };
    return s;
}

void HummingbirdProcessor::storeBeatboxProfile()
{
    uiState.setProperty ("beatProfile", beatbox.getProfile().toString(), nullptr);
}

//==============================================================================
bool HummingbirdProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();

    if (out != AudioChannelSet::mono() && out != AudioChannelSet::stereo())
        return false;

    return in == AudioChannelSet::mono() || in == AudioChannelSet::stereo() || in.isDisabled();
}

void HummingbirdProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    currentBlockSize = jmax (32, samplesPerBlock);
    const int capacity = jmax (1024, currentBlockSize);

    monoBuffer.setSize (1, capacity);
    voiceBuffer.setSize (1, capacity);
    clickBuffer.assign ((size_t) capacity, 0.0f);
    clickSamplesLeft = 0;
    generatedMidi.ensureSize (8192);
    instrumentMidi.ensureSize (8192);

    live.prepare (sampleRate, readLiveSettings());
    {
        hb::LiveSettings cal;
        cal.minFrequency = 55.0f;   // weit: tiefe bis hohe Stimmen
        cal.gateDb = -75.0f;
        calibrationEngine.prepare (sampleRate, cal);
        calibrationMidi.ensureSize (1024);
    }
    chordEngine.setSettings (readChordSettings());
    beatbox.prepare (sampleRate);
    beatbox.setSettings (readBeatboxSettings());
    liveMidi.ensureSize (4096);
    externalMidi.ensureSize (8192);
    sinkMidi.ensureSize (8192);
    scratchMidi.ensureSize (1024);
    soundingAnimal = -1;
    previewMidi.ensureSize (8192);
    beatWasOn = false;
    builtInSynth.prepare (sampleRate);
    builtInPad.prepare (sampleRate);
    builtInKit.prepare (sampleRate);
    liveWasOn = false;
    for (int slot = 0; slot < numSlots; ++slot)
    {
        smoothedVolume[(size_t) slot] = Decibels::decibelsToGain (params.getRawParameterValue (volumeParamId (slot))->load());
        slotMidi[(size_t) slot].ensureSize (8192);
    }
    smoothedDry = dryParam->load() / 100.0f;

    const ScopedLock sl (instrumentLock);
    for (auto& inst : instruments)
        if (inst != nullptr)
        {
            inst->setRateAndBufferSizeDetails (sampleRate, capacity);
            inst->prepareToPlay (sampleRate, capacity);
        }
    prepareInstrumentBuffer();
}

void HummingbirdProcessor::releaseResources()
{
    const ScopedLock sl (instrumentLock);
    for (auto& inst : instruments)
        if (inst != nullptr)
            inst->releaseResources();
}

void HummingbirdProcessor::prepareInstrumentBuffer()
{
    for (int slot = 0; slot < numSlots; ++slot)
    {
        int channels = 2;
        if (auto& inst = instruments[(size_t) slot])
            channels = jmax (2, inst->getTotalNumInputChannels(), inst->getTotalNumOutputChannels());
        slotBuffers[(size_t) slot].setSize (channels, jmax (1024, currentBlockSize));
    }
}

const char* HummingbirdProcessor::volumeParamId (int slot)
{
    static const char* ids[numSlots] = { "volume", "chordVolume", "drumVolume" };
    return ids[slotIndex (slot)];
}

String HummingbirdProcessor::builtInName (int slot)
{
    static const char* keys[numSlots] = { "cb.inst.flute", "cb.inst.pad", "cb.inst.kit" };
    return pb::tr (keys[slotIndex (slot)]);
}

int HummingbirdProcessor::channelForSlot (int slot) const noexcept
{
    const auto* p = slot == 0 ? melodyChannelParam : slot == 1 ? chordChannelParam : drumChannelParam;
    return jlimit (1, 16, (int) std::lround (p->load()));
}

int HummingbirdProcessor::slotForChannel (int channel) const noexcept
{
    for (int slot = 0; slot < numSlots; ++slot)
        if (channelForSlot (slot) == channel)
            return slot;
    return -1;
}

//==============================================================================
void HummingbirdProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midiMessages)
{
    ScopedNoDenormals noDenormals;

    const int n = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();

    if (n <= 0)
        return;

    if (n > monoBuffer.getNumSamples())   // Host hält sich nicht an die Blockgröße (selten)
    {
        monoBuffer.setSize (1, n, false, false, true);
        voiceBuffer.setSize (1, n, false, false, true);
        clickBuffer.resize ((size_t) n, 0.0f);
        for (auto& b : slotBuffers)
            b.setSize (b.getNumChannels(), n, false, false, true);
    }

    // 1. Stimme -> mono
    float* mono = monoBuffer.getWritePointer (0);
    if (numIn > 0)
    {
        FloatVectorOperations::copy (mono, buffer.getReadPointer (0), n);
        for (int ch = 1; ch < numIn; ++ch)
            FloatVectorOperations::add (mono, buffer.getReadPointer (ch), n);
        if (numIn > 1)
            FloatVectorOperations::multiply (mono, 1.0f / (float) numIn, n);
    }
    else
    {
        FloatVectorOperations::clear (mono, n);
    }
    {
        const auto range = FloatVectorOperations::findMinAndMax (mono, n);
        inputLevelDb = Decibels::gainToDecibels (jmax (std::abs (range.getStart()), std::abs (range.getEnd())), -140.0f);
    }

    // 2. Tempo und Taktposition vom Host
    bool hostPlaying = false;
    double ppq = 0.0, lastBar = 0.0;
    bool hasPpq = false;

    if (auto* hostHead = getPlayHead())
    {
        if (const auto pos = hostHead->getPosition())
        {
            if (const auto bpm = pos->getBpm())
            {
                hostBpm = *bpm;
                hostHasTempo = true;
            }

            if (const auto sig = pos->getTimeSignature(); sig.hasValue() && sig->numerator > 0 && sig->denominator > 0)
            {
                hostSigNumerator = sig->numerator;
                hostSigDenominator = sig->denominator;
            }

            hostPlaying = pos->getIsPlaying();
            if (const auto p = pos->getPpqPosition())
            {
                ppq = *p;
                hasPpq = true;
                lastBar = pos->getPpqPositionOfLastBarStart().orFallback (std::floor (ppq / 4.0) * 4.0);
            }
        }
    }

    // 3. Tempo, Takt und Aufnahme (mit Vorzähler)
    const double sampleRate = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    const double tempo = getRecordTempo();
    const double samplesPerQuarter = sampleRate * 60.0 / jmax (1.0, tempo);
    const auto [sigNum, sigDen] = getTimeSignature();
    const double beatLength = 4.0 / (double) sigDen;              // in Vierteln
    const double barLength = beatLength * (double) sigNum;

    bool clickActive = false;
    double clickStart = 0.0, clickSamplesPerQuarter = samplesPerQuarter, clickStop = 1.0e12;

    if (recording)
    {
        if (recordJustStarted.exchange (false))
        {
            // Uhr für Vorzähler und Metronom: läuft der Host, sein Takt, sonst eine eigene ab dem Start
            recordClockFromHost = hostPlaying && hasPpq;
            if (countingIn)
            {
                if (recordClockFromHost)
                {
                    countInEndPpq = lastBar + barLength;            // nächster Taktanfang, mindestens ein ganzer Takt
                    while (countInEndPpq - ppq < barLength - 1.0e-6)
                        countInEndPpq += barLength;
                }
                ownBeat = -barLength;
            }
            else
                ownBeat = 0.0;
        }

        // Host hält während der Aufnahme an -> mit eigener Uhr weiterzählen
        if (recordClockFromHost && ! (hostPlaying && hasPpq))
        {
            ownBeat = countingIn ? -(countInEndPpq - ppq) : 0.0;
            recordClockFromHost = false;
        }

        const bool wasCountingIn = countingIn;
        clickActive = wasCountingIn || metronomeEnabled;
        clickStart = recordClockFromHost ? ppq - lastBar : ownBeat;
        if (wasCountingIn && ! metronomeEnabled)
            clickStop = recordClockFromHost ? countInEndPpq - lastBar : 0.0;   // ohne Metronom: kein Klick mehr ab Aufnahmebeginn

        int startSample = 0;
        if (wasCountingIn)
        {
            const double remainingQuarters = recordClockFromHost ? countInEndPpq - ppq : -ownBeat;
            const double remainingSamples = remainingQuarters * samplesPerQuarter;
            countInBeatsLeft = (float) (remainingQuarters / beatLength);

            if (remainingSamples < (double) n)
            {
                startSample = jlimit (0, n, roundToInt (remainingSamples));
                countingIn = false;
                countInBeatsLeft = 0.0f;
                // Aufnahme beginnt genau auf dem Taktanfang
                recordStartOffsetBeats = 0.0;
                recordBpm = tempo;
                recordPositionCaptured = true;
            }
            else
                startSample = n;
        }

        if (! recordClockFromHost)
            ownBeat += (double) n / samplesPerQuarter;

        const SpinLock::ScopedTryLockType tl (recordLock);
        if (tl.isLocked() && ! recordBuffer.empty() && startSample < n)
        {
            if (! recordPositionCaptured)
            {
                // ohne Vorzähler: läuft der Host, beginnt die Aufnahme an ihrer Taktposition -> MIDI passt beim Ziehen auf den Takt
                recordStartOffsetBeats = (hostPlaying && hasPpq) ? jmax (0.0, ppq - lastBar) : 0.0;
                recordBpm = tempo;
                recordPositionCaptured = true;
            }

            const int len = recordLength;
            const int count = jmin (n - startSample, (int) recordBuffer.size() - len);
            if (count > 0)
                FloatVectorOperations::copy (recordBuffer.data() + len, mono + startSample, count);
            recordLength = len + count;

            if (len + count >= (int) recordBuffer.size())
            {
                recording = false;
                recordingFull = true;
            }
        }
    }
    else if (previewPlaying && metronomeEnabled)
    {
        clickActive = true;
        clickStart = previewBeat;
        clickSamplesPerQuarter = sampleRate * 60.0 / jmax (1.0, previewBpm);
    }

    // 4. Noten erzeugen: Singen (Melodie + Akkorde) oder Beatbox, sonst Vorhören
    generatedMidi.clear();
    externalMidi.clear();

    // Es klingt immer nur das offene Tier. Beim Tierwechsel: Live-Noten loslassen, alle Kanäle aus (Klang und MIDI).
    const int shownAnimal = liveAnimal.load();
    const int shownChannel = channelForSlot (shownAnimal);
    const bool animalChanged = soundingAnimal >= 0 && soundingAnimal != shownAnimal;
    if (animalChanged)
    {
        scratchMidi.clear();
        live.releaseNote (scratchMidi, 0);
        chordEngine.releaseAll (scratchMidi, 0);
        beatbox.releaseAll (scratchMidi, 0);
        scratchMidi.clear();
        liveWasOn = beatWasOn = false;
    }
    soundingAnimal = shownAnimal;
    live.setSettings (readLiveSettings());
    chordEngine.setSettings (readChordSettings());
    beatbox.setSettings (readBeatboxSettings());

    const bool previewing = previewPlaying;
    const bool cal = calibrating.load();
    const bool liveBlocked = editMode.load() && ! recording;   // Edit Mode: Live schweigt, außer beim Aufnehmen
    const bool playing = isLiveSwitchOn() && ! previewing && ! cal && ! liveBlocked;   // beim Kalibrieren keine Noten
    if (cal)
    {
        calibrationMidi.clear();
        calibrationEngine.process (mono, n, calibrationMidi);
    }
    else if (calibrationEngine.displayFrequency.load() > 0.0f)
        calibrationEngine.displayFrequency = 0.0f;
    const bool beatMode = (int) modeParam->load() == modeBeatbox;
    const bool liveOn = playing && ! beatMode;
    const bool beatOn = playing && beatMode;

    liveMidi.clear();
    if (liveOn)
    {
        live.process (mono, n, liveMidi);
        chordEngine.process (liveMidi, externalMidi);
    }
    else if (liveWasOn)
    {
        live.releaseNote (liveMidi, 0);
        chordEngine.process (liveMidi, externalMidi);
        chordEngine.releaseAll (externalMidi, 0);
        live.displayFrequency = 0.0f;
        live.displayNote = -1;
    }
    liveWasOn = liveOn;
    chordEngine.advance (n, externalMidi);   // Gleiten: abgewarteten Akkordwechsel ausführen

    if (beatOn)
        beatbox.process (mono, n, externalMidi);
    else if (beatWasOn)
        beatbox.releaseAll (externalMidi, 0);
    beatWasOn = beatOn;

    // Akkord aus der Palette (Bee · Live): klingt sofort und überschreibt die Akkorde zur Melodie
    if (! previewing && ! liveBlocked)
        chordEngine.processPalette (externalMidi);

    // Mithören in der App (Instrumente) nur, wenn eingeschaltet; sonst spielt das Programm, das MIDI empfängt
    const bool monitor = monitorParam->load() > 0.5f;
    if (monitor)
        generatedMidi.addEvents (externalMidi, 0, n, 0);
    else if (monitorWasOn)
        for (int ch = 1; ch <= 16; ++ch)
            generatedMidi.addEvent (MidiMessage::allNotesOff (ch), 0);
    monitorWasOn = monitor;

    float* voice = voiceBuffer.getWritePointer (0);
    FloatVectorOperations::clear (voice, n);
    previewMidi.clear();
    if (previewing || previewStopRequested)
    {
        renderPreview (previewMidi, n, voice);
        generatedMidi.addEvents (previewMidi, 0, n, 0);
    }

    // angetippte Noten (Drum-Pads, Akkord-Vorschau) klingen immer in der App
    {
        const SpinLock::ScopedTryLockType ml (manualLock);
        if (ml.isLocked() && ! manualMidi.isEmpty())
        {
            generatedMidi.addEvents (manualMidi, 0, 1, 0);
            manualMidi.clear();
        }
    }

    if (animalChanged)
        for (int ch = 1; ch <= 16; ++ch)
        {
            generatedMidi.addEvent (MidiMessage::allNotesOff (ch), 0);
            externalMidi.addEvent (MidiMessage::allNotesOff (ch), 0);
        }

    // erzeugte Noten an den MIDI-Ausgang der App: nur der Kanal des offenen Tiers (und "alle aus")
    if (auto* sink = midiSink.load())
    {
        sinkMidi.clear();
        for (const auto meta : externalMidi)
        {
            const auto msg = meta.getMessage();
            if (msg.getChannel() == shownChannel || msg.isAllNotesOff() || msg.isAllSoundOff())
                sinkMidi.addEvent (msg, meta.samplePosition);
        }
        sink->sendBlock (sinkMidi);
    }

    // 5. Instrumente spielen: jede Note an das Tier ihres Kanals (MIDI vom Host an das Hummingbird-Instrument)
    for (auto& m : slotMidi)
        m.clear();
    for (const auto meta : generatedMidi)
    {
        const auto msg = meta.getMessage();
        if (msg.isAllNotesOff() || msg.isAllSoundOff())
        {
            for (auto& m : slotMidi)
                m.addEvent (msg, meta.samplePosition);
            continue;
        }
        const int slot = msg.getChannel() > 0 ? slotForChannel (msg.getChannel()) : -1;
        if (slot == shownAnimal)   // die anderen Tiere bleiben stumm
            slotMidi[(size_t) slot].addEvent (msg, meta.samplePosition);
    }
    slotMidi[(size_t) shownAnimal].addEvents (midiMessages, 0, n, 0);   // MIDI vom Host spielt das offene Tier
    builtInKit.setNotes ((int) std::lround (kickNoteParam->load()), (int) std::lround (snareNoteParam->load()),
                         (int) std::lround (hatNoteParam->load()));

    std::array<int, numSlots> slotOuts {};
    {
        const ScopedTryLock sl (instrumentLock);

        if (sl.isLocked())
        {
            for (int slot = 0; slot < numSlots; ++slot)
            {
                auto& buf = slotBuffers[(size_t) slot];
                const int channels = buf.getNumChannels();
                AudioBuffer<float> view (buf.getArrayOfWritePointers(), channels, n);
                view.clear();

                if (auto& inst = instruments[(size_t) slot])
                {
                    inst->processBlock (view, slotMidi[(size_t) slot]);
                    slotOuts[(size_t) slot] = jmax (1, inst->getTotalNumOutputChannels());
                }
                else
                {
                    AudioBuffer<float> stereo (buf.getArrayOfWritePointers(), 2, n);
                    if (slot == 0)      builtInSynth.render (stereo, slotMidi[0], n);
                    else if (slot == 1) builtInPad.render (stereo, slotMidi[1], n);
                    else                builtInKit.render (stereo, slotMidi[2], n);
                    slotOuts[(size_t) slot] = 2;
                }
            }
        }
    }

    // Metronom-Klicks (Vorzähler, Aufnahme, Vorhören)
    const bool clicksRendered = clickActive || clickSamplesLeft > 0;
    if (clicksRendered)
        renderClicks (clickBuffer.data(), n, clickActive ? clickStart : -1.0e9, clickSamplesPerQuarter, beatLength, barLength, clickStop);

    // 6. Ausgang = Instrumente (je mit eigener Lautstärke) + Stimme
    const float targetDry = dryParam->load() / 100.0f;
    float peak = 0.0f;

    for (int ch = 0; ch < numOut; ++ch)
        FloatVectorOperations::clear (buffer.getWritePointer (ch), n);

    for (int slot = 0; slot < numSlots; ++slot)
    {
        const float target = Decibels::decibelsToGain (params.getRawParameterValue (volumeParamId (slot))->load(), -36.0f);
        const float start = smoothedVolume[(size_t) slot];
        float slotPeak = 0.0f;
        if (slotOuts[(size_t) slot] > 0)
            for (int ch = 0; ch < numOut; ++ch)
            {
                const float* src = slotBuffers[(size_t) slot].getReadPointer (jmin (ch, slotOuts[(size_t) slot] - 1));
                float* out = buffer.getWritePointer (ch);
                const float step = (target - start) / (float) n;
                for (int i = 0; i < n; ++i)
                {
                    const float v = src[i] * (start + step * (float) i);
                    out[i] += v;
                    slotPeak = jmax (slotPeak, std::abs (v));
                }
            }
        smoothedVolume[(size_t) slot] = target;
        slotLevelDb[(size_t) slot] = Decibels::gainToDecibels (slotPeak, -140.0f);
    }

    for (int ch = 0; ch < numOut; ++ch)
    {
        float* out = buffer.getWritePointer (ch);

        if (smoothedDry > 0.0f || targetDry > 0.0f)
        {
            const float step = (targetDry - smoothedDry) / (float) n;
            for (int i = 0; i < n; ++i)
                out[i] += mono[i] * (smoothedDry + step * (float) i);
        }

        if (previewing)
            FloatVectorOperations::add (out, voice, n);

        if (clicksRendered)
            FloatVectorOperations::add (out, clickBuffer.data(), n);

        peak = jmax (peak, buffer.getMagnitude (ch, 0, n));
    }

    for (int ch = numOut; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, n);

    smoothedDry = targetDry;
    outputLevelDb = Decibels::gainToDecibels (peak, -140.0f);

    // MIDI-Ausgang des Prozessors: die erkannten Noten und das Vorhören (für Tests und Hosts)
    externalMidi.addEvents (previewMidi, 0, n, 0);
    midiMessages.swapWith (externalMidi);
}

//==============================================================================
// Instrument

void HummingbirdProcessor::configureInstrumentBuses (AudioPluginInstance& inst)
{
    inst.disableNonMainBuses();

    auto layout = inst.getBusesLayout();
    for (auto& bus : layout.inputBuses)
        bus = AudioChannelSet::disabled();
    if (! layout.outputBuses.isEmpty())
        layout.outputBuses.getReference (0) = AudioChannelSet::stereo();

    if (! inst.setBusesLayout (layout))
    {
        layout = inst.getBusesLayout();
        if (! layout.outputBuses.isEmpty())
            layout.outputBuses.getReference (0) = AudioChannelSet::stereo();
        inst.setBusesLayout (layout);
    }
}

bool HummingbirdProcessor::loadInstrument (const PluginDescription& desc, String& error, int slot)
{
    jassert (MessageManager::existsAndIsCurrentThread());
    slot = slotIndex (slot);

    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    const int block = jmax (1024, currentBlockSize);

    auto inst = instrumentHost.getFormats().createPluginInstance (desc, sr, block, error);
    if (inst == nullptr)
    {
        if (error.isEmpty())
            error = pb::tr ("hb.instrument.loadFailed", desc.name);
        instrumentErrors[(size_t) slot] = error;
        sendChangeMessage();
        return false;
    }

    configureInstrumentBuses (*inst);
    inst->setNonRealtime (isNonRealtime());
    inst->setRateAndBufferSizeDetails (sr, block);
    inst->prepareToPlay (sr, block);

    closeInstrumentWindow (slot);

    std::unique_ptr<AudioPluginInstance> old;
    {
        const ScopedLock sl (instrumentLock);
        old = std::move (instruments[(size_t) slot]);
        instruments[(size_t) slot] = std::move (inst);
        prepareInstrumentBuffer();
    }

    if (old != nullptr)
        old->releaseResources();
    old.reset();

    instrumentErrors[(size_t) slot] = {};
    sendChangeMessage();
    return true;
}

void HummingbirdProcessor::unloadInstrument (int slot)
{
    slot = slotIndex (slot);
    closeInstrumentWindow (slot);

    std::unique_ptr<AudioPluginInstance> old;
    {
        const ScopedLock sl (instrumentLock);
        old = std::move (instruments[(size_t) slot]);
        prepareInstrumentBuffer();
    }

    old.reset();
    instrumentErrors[(size_t) slot] = {};
    sendChangeMessage();
}

String HummingbirdProcessor::getInstrumentName (int slot) const
{
    const auto& inst = instruments[(size_t) slotIndex (slot)];
    return inst != nullptr ? inst->getName() : builtInName (slot);
}

String HummingbirdProcessor::getInstrumentVendor (int slot) const
{
    const auto& inst = instruments[(size_t) slotIndex (slot)];
    return inst != nullptr ? inst->getPluginDescription().manufacturerName : pb::tr ("cb.inst.builtIn");
}

void HummingbirdProcessor::showInstrumentWindow (int slot)
{
    slot = slotIndex (slot);
    auto& inst = instruments[(size_t) slot];
    if (inst == nullptr)
        return;

    auto& window = instrumentWindows[(size_t) slot];
    if (window == nullptr)
    {
        WeakReference<HummingbirdProcessor> weak (this);
        window = std::make_unique<InstrumentWindow> (*inst, [weak, slot]
        {
            MessageManager::callAsync ([weak, slot]
            {
                if (auto* p = weak.get())
                    p->closeInstrumentWindow (slot);
            });
        });
    }

    window->toFront (true);
    sendChangeMessage();
}

void HummingbirdProcessor::closeInstrumentWindow (int slot)
{
    bool changed = false;
    for (int i = 0; i < numSlots; ++i)
        if ((slot < 0 || slot == i) && instrumentWindows[(size_t) i] != nullptr)
        {
            instrumentWindows[(size_t) i] = nullptr;
            changed = true;
        }
    if (changed)
        sendChangeMessage();
}

void HummingbirdProcessor::playNotes (int slot, const std::vector<int>& notes, int velocity, double seconds)
{
    const int channel = channelForSlot (slot);
    const auto now = Time::getMillisecondCounter();
    {
        const SpinLock::ScopedLockType ml (manualLock);
        for (int note : notes)
            if (isPositiveAndBelow (note, 128))
                manualMidi.addEvent (MidiMessage::noteOn (channel, note, (uint8) jlimit (1, 127, velocity)), 0);
    }
    for (int note : notes)
        manualOffs.push_back ({ slot, channel, note, now + (uint32) (seconds * 1000.0) });
}

void HummingbirdProcessor::restoreInstrument (const XmlElement& xml, int slot)
{
    if (auto* descXml = xml.getChildByName ("PLUGIN"))
    {
        PluginDescription desc;
        if (! desc.loadFromXml (*descXml))
            return;

        // verschoben? über den Namen in der bekannten Liste suchen
        if (! File (desc.fileOrIdentifier).exists())
            for (const auto& d : instrumentHost.getInstruments())
                if (d.name == desc.name && d.manufacturerName == desc.manufacturerName)
                    desc = d;

        String error;
        if (! loadInstrument (desc, error, slot))
        {
            instrumentErrors[(size_t) slotIndex (slot)] = pb::tr ("hb.instrument.missing", desc.name);
            sendChangeMessage();
            return;
        }

        MemoryBlock state;
        if (state.fromBase64Encoding (xml.getStringAttribute ("state")) && state.getSize() > 0)
            instruments[(size_t) slotIndex (slot)]->setStateInformation (state.getData(), (int) state.getSize());
    }
}

//==============================================================================
// Aufnahme

void HummingbirdProcessor::startRecording (int target)
{
    if (recording)
        return;

    recordTarget = (target == recordDrums || target == recordMelodyChords) ? target : (int) recordMelody;

    stopPreview();

    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    {
        const SpinLock::ScopedLockType sl (recordLock);
        recordBuffer.assign ((size_t) (sr * maxRecordSeconds), 0.0f);
        recordLength = 0;
        recordPositionCaptured = false;
        recordStartOffsetBeats = 0.0;
        recordBpm = getRecordTempo();
        recordSampleRate = sr;
    }

    recordingFull = false;
    countingIn = countInEnabled.load();
    countInBeatsLeft = 0.0f;
    recordJustStarted = true;
    recording = true;
    sendChangeMessage();
}

void HummingbirdProcessor::stopRecording()
{
    const bool wasRecording = recording.exchange (false);
    const bool stoppedInCountIn = countingIn.exchange (false);
    if (wasRecording && stoppedInCountIn && recordLength.load() == 0)
    {
        // im Vorzähler abgebrochen: nichts aufgenommen
        const SpinLock::ScopedLockType sl (recordLock);
        recordBuffer = {};
        sendChangeMessage();
        return;
    }
    if (! wasRecording && ! recordingFull)
        return;

    recordingFull = false;
    {
        const SpinLock::ScopedLockType sl (recordLock);
        const SpinLock::ScopedLockType pl (previewLock);
        recordedAudio.assign (recordBuffer.begin(), recordBuffer.begin() + recordLength.load());
        recordedSampleRate = recordSampleRate;
        recordedTarget = recordTarget;
        recordBuffer = {};
    }

    sendChangeMessage();
    analyseRecording();
}

double HummingbirdProcessor::getRecordingSeconds() const noexcept
{
    return recordLength.load() / (currentSampleRate > 0.0 ? currentSampleRate : 48000.0);
}

double HummingbirdProcessor::getRecordedSeconds() const noexcept
{
    return (double) recordedAudio.size() / recordedSampleRate;
}

//==============================================================================
// Tempo, Taktart, Vorzähler, Metronom

void HummingbirdProcessor::setUserBpm (double bpm)
{
    userBpm = jlimit (20.0, 300.0, std::round (bpm * 10.0) / 10.0);   // 20..300, eine Nachkommastelle
    uiState.setProperty ("userBpm", userBpm.load(), nullptr);
}

void HummingbirdProcessor::setTimeSignature (int numerator, int denominator)
{
    sigNumerator = jlimit (1, 16, numerator);
    sigDenominator = denominator == 8 ? 8 : (denominator == 2 ? 2 : 4);
    uiState.setProperty ("timeSig", String (sigNumerator.load()) + "/" + String (sigDenominator.load()), nullptr);
}

std::pair<int, int> HummingbirdProcessor::getTimeSignature() const noexcept
{
    if (hostSigNumerator.load() > 0)
        return { hostSigNumerator.load(), jmax (1, hostSigDenominator.load()) };
    return { sigNumerator.load(), sigDenominator.load() };
}

void HummingbirdProcessor::setCountIn (bool on)     { countInEnabled = on;     uiState.setProperty ("countIn", on, nullptr); }
void HummingbirdProcessor::setMetronome (bool on)   { metronomeEnabled = on;   uiState.setProperty ("metronome", on, nullptr); }
void HummingbirdProcessor::setAutoCorrect (bool on) { autoCorrectEnabled = on; uiState.setProperty ("autoCorrect", on, nullptr); }

void HummingbirdProcessor::loadRecordSettings()
{
    userBpm = jlimit (20.0, 300.0, std::round ((double) uiState.getProperty ("userBpm", 120.0) * 10.0) / 10.0);
    const auto sig = uiState.getProperty ("timeSig", "4/4").toString();
    sigNumerator = jlimit (1, 16, sig.upToFirstOccurrenceOf ("/", false, false).getIntValue());
    const int den = sig.fromFirstOccurrenceOf ("/", false, false).getIntValue();
    sigDenominator = den == 8 ? 8 : (den == 2 ? 2 : 4);
    countInEnabled = (bool) uiState.getProperty ("countIn", true);
    setLiveAnimal ((int) uiState.getProperty ("animal", 0));
    metronomeEnabled = (bool) uiState.getProperty ("metronome", false);
    autoCorrectEnabled = (bool) uiState.getProperty ("autoCorrect", true);   // Critter Band: Noten rasten beim Analysieren ein
    beatbox.setProfile (hb::beatbox::Profile::fromString (uiState.getProperty ("beatProfile", {}).toString()));
}

void HummingbirdProcessor::renderClicks (float* out, int numSamples, double startBeat, double samplesPerQuarter, double beatLength, double barLength,
                                          double stopBeat)
{
    // Klick: kurzer Sinus mit schnellem Abklingen, betonter erster Schlag im Takt
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    int nextTrigger = numSamples;
    double triggerBeat = 0.0;

    const auto findTrigger = [&] (int fromSample)
    {
        nextTrigger = numSamples;
        if (startBeat < -1.0e8)
            return;
        const double beatAtSample = startBeat + (double) fromSample / samplesPerQuarter;
        const double k = std::ceil (beatAtSample / beatLength - 1.0e-9);
        triggerBeat = k * beatLength;
        const double offset = (triggerBeat - startBeat) * samplesPerQuarter;
        if (offset < (double) numSamples && triggerBeat < stopBeat - 1.0e-9)
            nextTrigger = jmax (fromSample, (int) std::floor (offset));
    };

    findTrigger (0);

    for (int i = 0; i < numSamples; ++i)
    {
        if (i == nextTrigger)
        {
            const double inBar = std::fmod (std::fmod (triggerBeat, barLength) + barLength, barLength);
            const bool accent = inBar < 1.0e-6 || barLength - inBar < 1.0e-6;
            clickIncrement = MathConstants<double>::twoPi * (accent ? 1600.0 : 1000.0) / sr;
            clickPhase = 0.0;
            clickGain = accent ? 0.42f : 0.28f;
            clickDecay = (float) std::exp (-1.0 / (0.012 * sr));
            clickSamplesLeft = (int) (0.06 * sr);
            findTrigger (i + 1);
        }

        float s = 0.0f;
        if (clickSamplesLeft > 0)
        {
            s = clickGain * (float) std::sin (clickPhase);
            clickPhase += clickIncrement;
            clickGain *= clickDecay;
            --clickSamplesLeft;
        }
        out[i] = s;
    }
}

void HummingbirdProcessor::analyseRecording()
{
    if (recordedAudio.size() < 1000 || analysing)
        return;

    analysing = true;
    analysisProgress = 0.0f;
    cancelAnalysis = false;
    analysisInfo = pb::tr ("hb.analysis.running");
    sendChangeMessage();

    auto audio = std::make_shared<std::vector<float>> (recordedAudio);
    const double sr = recordedSampleRate;

    if (recordTarget == recordDrums)
    {
        // Frog: dieselbe Beatbox-Erkennung wie live, über die ganze Aufnahme
        const auto beatSettings = readBeatboxSettings();
        const auto profile = beatbox.getProfile();
        const double bpm = recordBpm, offset = recordStartOffsetBeats;
        analysisPool.addJob ([this, audio, sr, beatSettings, profile, bpm, offset, weak = WeakReference<HummingbirdProcessor> (this)]
        {
            hb::BeatboxDetector detector;
            detector.prepare (sr);
            detector.setSettings (beatSettings);
            detector.setProfile (profile);

            std::vector<hb::Note> hits;
            MidiBuffer out;
            const int total = (int) audio->size();
            for (int pos = 0; pos < total && ! cancelAnalysis.load(); pos += 512)
            {
                const int num = jmin (512, total - pos);
                out.clear();
                detector.process (audio->data() + pos, num, out);
                for (const auto meta : out)
                {
                    const auto m = meta.getMessage();
                    if (! m.isNoteOn())
                        continue;
                    const double seconds = (double) (pos + meta.samplePosition) / sr;
                    hits.push_back ({ m.getNoteNumber(), offset + seconds * bpm / 60.0, 0.25, m.getVelocity() });
                }
                analysisProgress = (float) pos / (float) jmax (1, total);
            }

            const double seconds = (double) total / sr;
            MessageManager::callAsync ([weak, h = std::move (hits), seconds]() mutable
            {
                if (auto* p = weak.get())
                    p->finishDrumAnalysis (std::move (h), seconds);
            });
        });
        return;
    }

    auto settings = analysisSettings;
    settings.minFrequency = jmin (settings.minFrequency, minFrequencyForRange ((int) rangeParam->load()) * 0.9f);
    const double bpm = recordBpm, offset = recordStartOffsetBeats;

    analysisPool.addJob ([this, audio, sr, settings, bpm, offset, weak = WeakReference<HummingbirdProcessor> (this)]
    {
        auto result = hb::transcribe (audio->data(), (int) audio->size(), sr, settings, [this] (float p)
        {
            analysisProgress = p;
            return ! cancelAnalysis.load();
        });

        const double seconds = (double) audio->size() / sr;
        MessageManager::callAsync ([weak, r = std::move (result), bpm, offset, seconds]() mutable
        {
            if (auto* p = weak.get())
                p->finishAnalysis (std::move (r), bpm, offset, seconds);
        });
    });
}

void HummingbirdProcessor::finishAnalysis (hb::TranscribeResult result, double bpm, double offsetBeats, double seconds)
{
    analysing = false;
    analysisProgress = 1.0f;

    if (result.cancelled)
    {
        analysisInfo = {};
        sendChangeMessage();
        return;
    }

    const int target = recordTarget == recordMelodyChords ? 1 : 0;   // Bee oder Hummingbird: jeweils die eigene Spur
    hb::NoteSequence seq;
    seq.bpm = bpm;
    seq.audioOffset = offsetBeats;
    seq.notes = hb::sequence::fromTimedNotes (result.notes, bpm, offsetBeats);
    hb::sequence::removeOverlaps (seq.notes);

    // Gesungene Noten beim Analysieren auf die Tonart einrasten (HANDOFF §5.1, §7.2)
    int corrected = 0;
    const int scaleType = (int) scaleParam->load();
    if (autoCorrectEnabled && scaleType != hb::scales::chromatic)
        corrected = hb::sequence::snapToScale (seq.notes, (int) rootParam->load(), scaleType);

    const double beatsPerSecond = bpm / 60.0;
    curve.clear();
    curve.reserve (result.curve.size());
    for (const auto& p : result.curve)
        curve.push_back ({ offsetBeats + p.time * beatsPerSecond, p.midi >= 0.0f ? p.midi - result.tuningCents / 100.0f : -1.0f });

    analysisInfo = pb::tr ("hb.analysis.result", (int) seq.notes.size(), String (seconds, 1));
    if (std::abs (result.tuningCents) >= 5.0f)
        analysisInfo << pb::tr ("hb.analysis.tuned", (result.tuningCents > 0 ? "+" : "") + String (roundToInt (result.tuningCents)));

    if (corrected > 0)
        analysisInfo << pb::tr (corrected == 1 ? "hb.analysis.snapped1" : "hb.analysis.snappedN", corrected);

    if (recordTarget == recordMelodyChords)
        seq.chords = chordsForMelody (seq.notes);   // Bee: Akkorde gleich nach der Aufnahme

    setSequence (seq, pb::tr ("hb.undo.analysis"), false, target);
}

void HummingbirdProcessor::finishDrumAnalysis (std::vector<hb::Note> drums, double seconds)
{
    analysing = false;
    analysisProgress = 1.0f;
    if (cancelAnalysis)
    {
        analysisInfo = {};
        sendChangeMessage();
        return;
    }

    auto seq = sequences[2];
    seq.bpm = recordBpm;
    seq.audioOffset = recordStartOffsetBeats;
    seq.drums = std::move (drums);
    hb::sequence::sort (seq.drums);
    analysisInfo = pb::tr ("cb.analysis.drums", (int) seq.drums.size(), String (seconds, 1));
    setSequence (seq, pb::tr ("hb.undo.analysis"), false, 2);
}

//==============================================================================
// Notenspur

bool HummingbirdProcessor::importMidi (const File& file, int animal, double atBeat, double grid)
{
    FileInputStream in (file);
    MidiFile midi;
    return in.openedOk() && midi.readFrom (in) && importMidi (midi, animal, atBeat, grid);
}

bool HummingbirdProcessor::importMidi (const MidiFile& midi, int animal, double atBeat, double grid)
{
    std::vector<hb::midiimport::ImportedNote> notes;
    if (! hb::midiimport::read (midi, notes) || notes.empty())
        return false;

    hb::midiimport::Options o;
    o.grid = grid > 0.0 ? grid : 0.25;
    const auto [num, den] = getTimeSignature();
    o.barLength = 4.0 / (double) den * (double) num;
    o.keyRoot = getKeyRoot();
    o.scale = getKeyScale();
    o.four = getChordsFour();
    o.melodyChannel = (int) std::lround (melodyChannelParam->load());
    o.chordChannel = (int) std::lround (chordChannelParam->load());
    o.drumChannel = (int) std::lround (drumChannelParam->load());
    o.kick = (int) std::lround (kickNoteParam->load());
    o.snare = (int) std::lround (snareNoteParam->load());
    o.hat = (int) std::lround (hatNoteParam->load());

    bool follow = false;
    const auto target = (hb::midiimport::Target) jlimit (0, 2, animal);
    const int a = track (animal);
    const auto result = hb::midiimport::apply (sequences[(size_t) a], notes, target, atBeat, o, &follow);
    if (result == sequences[(size_t) a])
        return false;
    setSequence (result, pb::tr ("cb.undo.importMidi"), follow, a);
    return true;
}

void HummingbirdProcessor::setSequence (const hb::NoteSequence& input, const String& actionName, bool followMelody, int animal)
{
    const int a = track (animal);
    auto s = input;
    const bool melodyChords = std::any_of (s.chords.begin(), s.chords.end(), [] (const auto& c) { return c.melody >= 0; });
    if (followMelody || melodyChords)
        hb::sequence::syncChords (s, (int) rootParam->load(), (int) scaleParam->load(), getChordsFour());

    if (s == sequences[(size_t) a])
        return;

    auto& undo = undoManagers[(size_t) a];
    undo.beginNewTransaction (actionName);
    undo.perform (new SequenceChange (*this, a, sequences[(size_t) a], s));
}

void HummingbirdProcessor::applySequence (const hb::NoteSequence& s, int animal)
{
    {
        const ScopedLock sl (sequenceLock);
        sequences[(size_t) track (animal)] = s;
    }

    if (previewPlaying)
        rebuildPreviewSchedule (getPreviewBeat());

    sendChangeMessage();
}

std::vector<hb::ChordEvent> HummingbirdProcessor::chordsForMelody (const std::vector<hb::Note>& notes) const
{
    return hb::sequence::chordsPerNote (notes, (int) rootParam->load(), (int) scaleParam->load(), getChordsFour());
}

void HummingbirdProcessor::applyKey (int root, int scale)
{
    if (auto* p = params.getParameter ("root"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) jlimit (0, 11, root)));
    if (auto* p = params.getParameter ("scale"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) jlimit (0, hb::scales::numTypes - 1, scale)));

    // Tonart gilt für das ganze Projekt: beide Melodiespuren (Hummingbird, Bee), je ein Undo-Schritt im eigenen Tier
    for (int a = 0; a < 2; ++a)
    {
        auto seq = sequences[(size_t) a];
        hb::sequence::snapToScale (seq.notes, root, scale);
        // Akkorde, deren Melodie sich nicht geändert hat, bleiben, solange sie passen; die übrigen macht syncChords neu
        for (auto& c : seq.chords)
            if (c.melody >= 0 && c.custom.empty() && ! c.isEmpty() && c.quality >= 0 && c.quality < hb::harmony::numTypes
                && ! hb::harmony::fitsKey (c.root, c.quality, root, scale))
            {
                const auto [r, t] = hb::harmony::chordForMelody (c.melody, root, scale, getChordsFour());
                c.root = r;
                c.quality = t;
            }
        setSequence (seq, pb::tr ("cb.undo.key"), false, a);
    }
}

bool HummingbirdProcessor::getChordsFour() const noexcept
{
    return (int) chordTypeParam->load() == hb::chords::diatonicSeventh;
}

void HummingbirdProcessor::setChordsFour (bool four)
{
    if (auto* p = params.getParameter ("chordType"))
        p->setValueNotifyingHost (p->convertTo0to1 ((float) (four ? hb::chords::diatonicSeventh : hb::chords::diatonicTriad)));

    // vorhandene Akkordspur folgt (gleiche Akkorde neu: Stufenakkord als Drei- bzw. Vierklang)
    if (! sequences[1].chords.empty())
    {
        auto seq = sequences[1];
        const auto chords = degreeChordsForKey();
        for (auto& c : seq.chords)
        {
            if (c.isEmpty() || c.melody < 0)
                continue;
            for (const auto& d : chords)
                if (d.root == c.root && (c.quality == d.triad || c.quality == d.seventh))
                    c.quality = four ? d.seventh : d.triad;
        }
        hb::sequence::setChordSize (seq.chords, four);
        setSequence (seq, pb::tr ("hb.undo.chords"), false, 1);
    }
}

void HummingbirdProcessor::generateChords()
{
    auto seq = sequences[1];   // Akkorde gehören zur Bee
    seq.chords = chordsForMelody (seq.notes);
    setSequence (seq, pb::tr ("hb.undo.chords"), false, 1);
}

//==============================================================================
// Vorhören

void HummingbirdProcessor::rebuildPreviewSchedule (double fromBeat)
{
    const double sr = currentSampleRate > 0.0 ? currentSampleRate : 48000.0;
    const bool withMelody = (previewTracks & previewMelody) != 0, withChords = (previewTracks & previewChords) != 0,
               withDrums = (previewTracks & previewDrums) != 0;
    // jede Spur kommt aus ihrem Tier: Melodie = Hummingbird, Akkorde = Bee, Drums = Frog; Tempo der ersten gewählten
    const auto& base = sequences[withMelody ? 0 : withChords ? 1 : withDrums ? 2 : (size_t) track (-1)];
    const double samplesPerBeat = sr * 60.0 / base.bpm;

    std::vector<ScheduledEvent> events;
    events.reserve (sequences[0].notes.size() * 2);
    juce::int64 end = 0;
    const int melodyCh = channelForSlot (0), chordCh = channelForSlot (1), drumCh = channelForSlot (2);

    for (const auto& note : withMelody ? sequences[0].notes : std::vector<hb::Note>())
    {
        const auto on = (juce::int64) std::llround (note.start * samplesPerBeat);
        const auto off = jmax (on + 1, (juce::int64) std::llround (note.end() * samplesPerBeat));
        events.push_back ({ on, MidiMessage::noteOn (melodyCh, note.pitch, (uint8) note.velocity) });
        events.push_back ({ off, MidiMessage::noteOff (melodyCh, note.pitch) });
        end = jmax (end, off);
    }

    // Akkordspur auf dem Akkord-Kanal, etwas leiser
    for (const auto& chord : withChords ? sequences[1].chords : std::vector<hb::ChordEvent>())
    {
        const auto on = (juce::int64) std::llround (chord.start * samplesPerBeat);
        const auto off = jmax (on + 1, (juce::int64) std::llround (chord.end() * samplesPerBeat) - 1);
        // Bee spielt den vollständigen Akkord: die Akkordtöne liegen unter der Melodie, deren Ton gehört dazu
        // (spielt die Melodiespur nicht mit, übernimmt Bee ihn auf dem Akkord-Kanal)
        auto tones = chord.pitches();
        if (! withMelody && chord.melody >= 0 && std::find (tones.begin(), tones.end(), chord.melody) == tones.end())
            tones.push_back (chord.melody);
        for (int p : tones)
        {
            events.push_back ({ on, MidiMessage::noteOn (chordCh, p, (uint8) 72) });
            events.push_back ({ off, MidiMessage::noteOff (chordCh, p) });
        }
        end = jmax (end, off);
    }

    // Drums des Froschs auf dem Drum-Kanal
    for (const auto& note : withDrums ? sequences[2].drums : std::vector<hb::Note>())
    {
        const auto on = (juce::int64) std::llround (note.start * samplesPerBeat);
        const auto off = jmax (on + 1, (juce::int64) std::llround (note.end() * samplesPerBeat));
        events.push_back ({ on, MidiMessage::noteOn (drumCh, note.pitch, (uint8) note.velocity) });
        events.push_back ({ off, MidiMessage::noteOff (drumCh, note.pitch) });
        end = jmax (end, off);
    }

    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b)
    {
        if (a.sample != b.sample) return a.sample < b.sample;
        return a.message.isNoteOff() && ! b.message.isNoteOff();   // erst aus, dann an
    });

    if ((int) events.size() > maxScheduledEvents)
        events.resize ((size_t) maxScheduledEvents);

    const auto voiceOffset = (juce::int64) std::llround (base.audioOffset * samplesPerBeat);
    // Stimme nur zur passenden Spur: Gesang zu Melodie/Akkorden, Beatbox zu den Drums
    voiceInPreview = previewWithVoice && ! recordedAudio.empty()
                  && (recordedTarget == recordDrums ? withDrums : (withMelody || withChords));
    if (voiceInPreview)
        end = jmax (end, voiceOffset + (juce::int64) recordedAudio.size());

    const auto position = (juce::int64) std::llround (jmax (0.0, fromBeat) * samplesPerBeat);

    const SpinLock::ScopedLockType sl (previewLock);
    previewChannels[0] = melodyCh;
    previewChannels[1] = chordCh;
    previewChannels[2] = drumCh;
    schedule.assign (events.begin(), events.end());   // Kapazität ist reserviert -> keine Speicheranforderung
    scheduleIndex = 0;
    while (scheduleIndex < schedule.size() && schedule[scheduleIndex].sample < position)
        ++scheduleIndex;

    previewPosition = position;
    previewEnd = end + (juce::int64) (sr * 0.3);
    voiceOffsetSamples = voiceOffset;
    previewBpm = base.bpm;
    previewBeat = fromBeat;
}

void HummingbirdProcessor::startPreview (double fromBeat, int tracks)
{
    if (recording)
        return;

    previewTracks = tracks & previewAll;

    rebuildPreviewSchedule (fromBeat);
    previewStopRequested = false;
    previewFlush = true;
    previewPlaying = true;
    sendChangeMessage();
}

void HummingbirdProcessor::stopPreview()
{
    if (previewPlaying)
        previewStopRequested = true;
}

double HummingbirdProcessor::getPreviewBeat() const noexcept
{
    return previewBeat;
}

void HummingbirdProcessor::renderPreview (MidiBuffer& out, int numSamples, float* voiceOut)
{
    const SpinLock::ScopedTryLockType sl (previewLock);
    if (! sl.isLocked())
        return;

    const auto releaseAll = [this, &out]
    {
        for (int note = 0; note < 128; ++note)
        {
            if (previewNotes[note])
            {
                out.addEvent (MidiMessage::noteOff (previewChannels[0], note), 0);
                previewNotes[note] = false;
            }
            if (previewChordNotes[note])
            {
                out.addEvent (MidiMessage::noteOff (previewChannels[1], note), 0);
                previewChordNotes[note] = false;
            }
            if (previewDrumNotes[note])
            {
                out.addEvent (MidiMessage::noteOff (previewChannels[2], note), 0);
                previewDrumNotes[note] = false;
            }
        }
    };

    if (previewStopRequested.exchange (false))
    {
        releaseAll();
        previewPlaying = false;
        return;
    }

    if (previewFlush.exchange (false))
        releaseAll();

    const auto start = previewPosition, end = start + numSamples;

    while (scheduleIndex < schedule.size() && schedule[scheduleIndex].sample < end)
    {
        const auto& e = schedule[scheduleIndex++];
        const int pos = (int) jlimit ((juce::int64) 0, (juce::int64) numSamples - 1, e.sample - start);
        out.addEvent (e.message, pos);

        const int ch = e.message.getChannel();
        bool* held = ch == previewChannels[0] ? previewNotes : ch == previewChannels[1] ? previewChordNotes : previewDrumNotes;
        if (e.message.isNoteOn())       held[e.message.getNoteNumber()] = true;
        else if (e.message.isNoteOff()) held[e.message.getNoteNumber()] = false;
    }

    if (voiceInPreview && ! recordedAudio.empty() && std::abs (recordedSampleRate - currentSampleRate) < 1.0)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto idx = start + i - voiceOffsetSamples;
            if (idx >= 0 && idx < (juce::int64) recordedAudio.size())
                voiceOut[i] = recordedAudio[(size_t) idx];
        }
    }

    previewPosition = end;
    previewBeat = (double) end / currentSampleRate * previewBpm / 60.0;

    if (end >= previewEnd)
    {
        releaseAll();
        previewPlaying = false;
    }
}

//==============================================================================
void HummingbirdProcessor::timerCallback()
{
    if (recordingFull)
        stopRecording();

    // angetippte Noten (playNotes) wieder beenden
    if (! manualOffs.empty())
    {
        const auto now = Time::getMillisecondCounter();
        const SpinLock::ScopedLockType ml (manualLock);
        for (auto it = manualOffs.begin(); it != manualOffs.end();)
        {
            if ((int) (now - it->at) >= 0)
            {
                manualMidi.addEvent (MidiMessage::noteOff (it->channel, it->note), 0);
                it = manualOffs.erase (it);
            }
            else
                ++it;
        }
    }
}

//==============================================================================
void HummingbirdProcessor::getStateInformation (MemoryBlock& destData)
{
    ValueTree root ("Hummingbird");
    root.setProperty ("version", JucePlugin_VersionString, nullptr);
    if (presetManager != nullptr)
        presetManager->writeModifiedFlag();   // "*" nach dem Neuladen erhalten
    root.appendChild (params.copyState(), nullptr);

    {
        const ScopedLock sl (sequenceLock);
        for (int a = 0; a < 3; ++a)
        {
            auto tree = sequences[(size_t) a].toValueTree();
            tree.setProperty ("animal", a, nullptr);   // seit den getrennten Spuren
            root.appendChild (tree, nullptr);
        }
    }

    root.appendChild (uiState.createCopy(), nullptr);

    auto xml = root.createXml();

    {
        // Instrumente je Tier: "Instrument" (Hummingbird, wie bisher), "Instrument1" (Bee), "Instrument2" (Frog)
        const ScopedLock sl (instrumentLock);
        for (int slot = 0; slot < numSlots; ++slot)
            if (auto& instrument = instruments[(size_t) slot])
            {
                auto* inst = xml->createNewChildElement (slot == 0 ? String ("Instrument") : "Instrument" + String (slot));
                inst->addChildElement (instrument->getPluginDescription().createXml().release());

                MemoryBlock state;
                instrument->getStateInformation (state);
                inst->setAttribute ("state", state.toBase64Encoding());
            }
    }

    copyXmlToBinary (*xml, destData);
}

void HummingbirdProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName ("Hummingbird"))
        return;

    if (auto* p = xml->getChildByName (params.state.getType()))
    {
        auto tree = ValueTree::fromXml (*p);

        migrateParameters (tree);

        params.replaceState (tree);
        presets().stateRestored();
    }

    std::array<std::shared_ptr<XmlElement>, numSlots> instrumentXml;
    for (int slot = 0; slot < numSlots; ++slot)
        if (auto* inst = xml->getChildByName (slot == 0 ? String ("Instrument") : "Instrument" + String (slot)))
            instrumentXml[(size_t) slot] = std::make_shared<XmlElement> (*inst);

    // Spuren je Tier; ältere Zustände hatten eine gemeinsame Spur: die Melodie bekommen Hummingbird und Bee als
    // getrennte Kopien (Bee mit ihren Akkorden), die Drums der Frosch
    auto seqs = std::make_shared<std::array<hb::NoteSequence, 3>>();
    bool perAnimal = false;
    for (auto* s : xml->getChildWithTagNameIterator ("Sequence"))
    {
        const auto tree = ValueTree::fromXml (*s);
        if (tree.hasProperty ("animal"))
        {
            (*seqs)[(size_t) jlimit (0, 2, (int) tree.getProperty ("animal"))] = hb::NoteSequence::fromValueTree (tree);
            perAnimal = true;
        }
        else if (! perAnimal)
        {
            const auto shared = hb::NoteSequence::fromValueTree (tree);
            for (auto& part : *seqs)
                part = shared;
            (*seqs)[0].chords.clear();   // Hummingbird: nur die Melodie
            (*seqs)[0].drums.clear();
            (*seqs)[1].drums.clear();    // Bee: Melodie und Akkorde
            (*seqs)[2].notes.clear();    // Frog: nur die Drums
            (*seqs)[2].chords.clear();
        }
    }

    ValueTree ui ("Ui");
    if (auto* u = xml->getChildByName ("Ui"))
        ui = ValueTree::fromXml (*u);

    // Instrument und Notenspur nur auf dem Message-Thread anfassen
    auto apply = [this, instrumentXml, seqs, ui]
    {
        uiState.copyPropertiesAndChildrenFrom (ui, nullptr);
        loadRecordSettings();
        for (int a = 0; a < 3; ++a)
        {
            applySequence ((*seqs)[(size_t) a], a);
            undoManagers[(size_t) a].clearUndoHistory();
        }

        for (int slot = 0; slot < numSlots; ++slot)
        {
            if (instrumentXml[(size_t) slot] != nullptr)
                restoreInstrument (*instrumentXml[(size_t) slot], slot);
            else if (instruments[(size_t) slot] != nullptr)
                unloadInstrument (slot);
        }
    };

    if (MessageManager::existsAndIsCurrentThread())
        apply();
    else
        MessageManager::callAsync ([weak = WeakReference<HummingbirdProcessor> (this), apply]
        {
            if (weak.get() != nullptr)
                apply();
        });
}

//==============================================================================
AudioProcessorEditor* HummingbirdProcessor::createEditor()
{
    return new HummingbirdEditor (*this);
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new HummingbirdProcessor();
}

//==============================================================================
void HummingbirdProcessor::loadDemo (int animal)
{
    // Beispiel-Spuren wie im Entwurf (Main.dc.html rec0 in Achteln, Bee.dc.html M0 in Vierteln)
    hb::NoteSequence seq;
    seq.bpm = 96.0;
    curve.clear();

    if (animal == 1)
    {
        const int m0[][3] = { { 69, 0, 2 }, { 72, 2, 1 }, { 71, 3, 1 }, { 72, 4, 2 }, { 67, 6, 2 }, { 69, 8, 1 }, { 72, 9, 1 },
                              { 77, 10, 2 }, { 76, 12, 2 }, { 74, 14, 1 }, { 71, 15, 1 }, { 69, 16, 3 }, { 71, 19, 1 },
                              { 72, 20, 2 }, { 67, 22, 2 }, { 64, 24, 2 }, { 67, 26, 1 }, { 71, 27, 1 }, { 69, 28, 1 },
                              { 65, 29, 1 }, { 62, 30, 2 } };
        for (const auto& m : m0)
            seq.notes.push_back ({ hb::scales::snap (m[0], (int) rootParam->load(), (int) scaleParam->load()),
                                   (double) m[1], (double) m[2], 100 });
        seq.chords = chordsForMelody (seq.notes);
    }
    else if (animal == 2)
    {
        const int kick[] = { 0, 6, 8, 11, 16, 22, 24, 27, 30 }, snare[] = { 4, 12, 20, 28 },
                  hat[] = { 0, 2, 6, 8, 10, 14, 16, 18, 22, 24, 26, 30 };
        const int k = (int) std::lround (kickNoteParam->load()), sn = (int) std::lround (snareNoteParam->load()),
                  h = (int) std::lround (hatNoteParam->load());
        for (int st : kick)  seq.drums.push_back ({ k, st * 0.25, 0.25, 110 });
        for (int st : snare) seq.drums.push_back ({ sn, st * 0.25, 0.25, 100 });
        for (int st : hat)   seq.drums.push_back ({ h, st * 0.25, 0.25, 80 });
        hb::sequence::sort (seq.drums);
    }
    else
    {
        const int rec0[][3] = { { 57, 0, 2 }, { 60, 2, 1 }, { 62, 3, 1 }, { 64, 4, 2 }, { 60, 6, 1 }, { 64, 8, 2 }, { 67, 10, 1 },
                                { 65, 11, 1 }, { 64, 12, 2 }, { 62, 14, 2 }, { 60, 16, 3 }, { 62, 20, 1 }, { 64, 21, 1 },
                                { 67, 22, 2 }, { 69, 24, 4 }, { 67, 28, 3 } };
        for (const auto& m : rec0)
            seq.notes.push_back ({ hb::scales::snap (m[0], (int) rootParam->load(), (int) scaleParam->load()),
                                   m[1] * 0.5, m[2] * 0.5, 100 });
    }

    analysisInfo = {};
    applySequence (seq, animal);
}
