#include "LiveNoteEngine.h"

namespace hb
{
//==============================================================================
void LivePitchTracker::prepare (double rate, float minFrequency)
{
    sampleRate = rate;
    decimator.prepare (rate);

    // Platz für die tiefste unterstützte Stimmlage, damit setMinFrequency später nichts anlegen muss
    const int maxLagLimit = (int) std::ceil (decimator.getOutputRate() / lowestSupportedFrequency) + 2;
    capacity = 2 * maxLagLimit;
    ring.assign ((size_t) capacity * 2, 0.0f);
    diff.assign ((size_t) maxLagLimit + 2, 1.0f);

    hop = std::max (8, (int) std::lround (decimator.getOutputRate() * 0.002));   // 2 ms
    setMinFrequency (minFrequency);
    reset();
}

void LivePitchTracker::setMinFrequency (float minFrequency) noexcept
{
    const double outRate = decimator.getOutputRate();
    const float f = std::max (lowestSupportedFrequency, minFrequency);
    maxLag = std::min ((int) diff.size() - 2, (int) std::ceil (outRate / f) + 1);
    window = maxLag;   // ein Fenster = eine Periode des tiefsten Tons
    minLag = std::max (2, (int) std::floor (outRate / highestFrequency));
}

void LivePitchTracker::reset() noexcept
{
    decimator.reset();
    std::fill (ring.begin(), ring.end(), 0.0f);
    writePos = 0;
    filled = 0;
    hopCounter = 0;
}

void LivePitchTracker::analyse (PitchFrame& frame) noexcept
{
    // Kürzeste Teilanalyse braucht 2 x (maxLag / 4) Samples
    const int shortestLag = std::max (minLag * 2 + 2, maxLag / 4);
    if (filled < 2 * shortestLag)
        return;

    // Die jüngsten n Samples liegen dank Doppelpuffer zusammenhängend vor
    const auto recent = [this] (int n) { return ring.data() + (writePos - n + capacity) % capacity; };

    // Pegel über das jüngste kurze Fenster (reagiert schnell auf Einsätze)
    {
        const int n = shortestLag * 2;
        const float* x = recent (n);
        double energy = 0.0;
        for (int j = 0; j < n; ++j)
            energy += (double) x[j] * x[j];
        frame.levelDb = gainToDb ((float) std::sqrt (energy / n));
    }

    if (frame.levelDb < -80.0f)
        return;

    // Mehrstufig: volles Fenster (tiefster Ton), dann halbes und Viertel-Fenster über die jüngsten Samples.
    // Nach einem Einsatz enthält das volle Fenster noch Stille - die kurzen Fenster sehen schon nur den Ton
    // und erkennen höhere Töne früher. Ein kurzes Fenster zählt nur, wenn es sehr sicher ist und tau gut
    // im eigenen Bereich liegt (tiefe Töne passen nicht hinein und liefern dort keine tiefe Mulde).
    float bestValue = 1.0f, bestTau = 0.0f;
    static constexpr float scales[] = { 1.0f, 0.84f, 0.71f, 0.6f, 0.5f, 0.42f, 0.35f, 0.3f, 0.25f };

    for (int scale = 0; scale < (int) std::size (scales); ++scale)
    {
        const int lag = (int) std::lround (maxLag * scales[scale]);
        const int win = std::max (minLag * 2, (int) std::lround (lag * windowRatio));
        const int span = lag + win;
        if (lag < minLag * 2 + 2 || filled < span)
            continue;

        const float* x = recent (span);

        // nur gleichmäßig laute Abschnitte: direkt nach einem Einsatz (Stille + Ton im Fenster) liefert YIN
        // sonst eine falsche Mulde
        double first = 0.0, second = 0.0;
        for (int j = 0; j < span / 2; ++j)
        {
            first += (double) x[j] * x[j];
            second += (double) x[j + span / 2] * x[j + span / 2];
        }

        if (first < 0.35 * second || second < 0.35 * first)
            continue;

        yin::cmndf (x, win, lag, diff.data());

        float value = 1.0f;
        const float tau = yin::pick (diff.data(), minLag, lag, 0.15f, value);

        if (scale == 0)
        {
            bestValue = value;
            bestTau = tau;
            if (value < 0.2f)
                break;
        }
        else if (value < 0.1f && tau < 0.9f * (float) lag && value < bestValue)
        {
            bestValue = value;
            bestTau = tau;
            break;
        }
    }

    frame.aperiodicity = bestValue;
    if (bestTau > 0.0f && bestValue < 0.5f)
        frame.frequency = (float) (decimator.getOutputRate() / bestTau);
}

//==============================================================================
void LiveNoteEngine::prepare (double rate, const LiveSettings& s)
{
    sampleRate = rate;
    tracker.prepare (rate, s.minFrequency);
    setSettings (s);
    reset();
}

void LiveNoteEngine::setSettings (const LiveSettings& s) noexcept
{
    if (s.minFrequency != settings.minFrequency)
        tracker.setMinFrequency (s.minFrequency);

    settings = s;

    const float st = juce::jlimit (0.0f, 1.0f, s.stability);
    onFrames = 2 + (int) std::lround (st * 2.0f);          // 4 ... 8 ms
    changeFrames = 3 + (int) std::lround (st * 12.0f);     // 6 ... 30 ms
    hysteresis = 0.15f + st * 0.35f;                       // Halbtöne über die Mitte hinaus
    offFrames = (int) std::lround (0.045 / tracker.getHopSeconds());
}

void LiveNoteEngine::reset() noexcept
{
    tracker.reset();
    historyCount = historyPos = 0;
    activeNote = soundingNote = -1;
    onCounter = changeCounter = offCounter = 0;
    changeCandidate = -1;
    lastBend = 8192;
    displayNote = -1;
    displayFrequency = 0.0f;
}

double LiveNoteEngine::getEstimatedLatencySeconds() const noexcept
{
    // Erfahrungswert aus PitchTest: im Schnitt kommt das Note-On, wenn gut 4/5 des Fensters gefüllt sind
    return tracker.getSpanSeconds() * 0.85 + onFrames * tracker.getHopSeconds();
}

void LiveNoteEngine::process (const float* mono, int numSamples, juce::MidiBuffer& out)
{
    tracker.process (mono, numSamples, [this, &out, numSamples] (const PitchFrame& frame, int pos)
    {
        handleFrame (frame, juce::jlimit (0, numSamples - 1, pos), out);
    });
}

float LiveNoteEngine::medianOfHistory() const noexcept
{
    float values[historySize];
    const int n = std::min (historyCount, historySize);

    for (int i = 0; i < n; ++i)   // die jüngsten n Werte
        values[i] = history[(historyPos - 1 - i + historySize) % historySize];

    std::sort (values, values + n);
    return values[n / 2];
}

int LiveNoteEngine::chooseNote (float midi) const noexcept
{
    return scales::nearest (midi, settings.root, settings.scale);
}

int LiveNoteEngine::velocityFor (float levelDb) const noexcept
{
    if (! settings.dynamicVelocity)
        return 100;

    const float t = juce::jlimit (0.0f, 1.0f, (levelDb - settings.gateDb) / 36.0f);
    return juce::jlimit (1, 127, (int) std::lround (40.0f + t * 87.0f));
}

bool LiveNoteEngine::bendActive() const noexcept
{
    // mit Tonart entscheidet Retune Speed (0 = harte Noten), ohne Tonart der Pitch-Bend-Schalter
    return settings.scale != scales::chromatic ? settings.retuneMs > 0.5f : settings.pitchBend;
}

float LiveNoteEngine::bendOffset (float deviation, bool noteStart) noexcept
{
    if (settings.scale == scales::chromatic)
        return deviation;

    // Retune: der langsame Anteil der Abweichung wird in ~retuneMs weggezogen, schnelle Bewegung (Vibrato) bleibt
    if (noteStart)
        retuneCorrection = 0.0f;
    const double tau = std::max (0.001, settings.retuneMs / 1000.0 / 3.0);
    const float a = (float) (1.0 - std::exp (-tracker.getHopSeconds() / tau));
    retuneCorrection += (deviation - retuneCorrection) * a;
    return deviation - retuneCorrection;
}

void LiveNoteEngine::startNote (int note, float levelDb, juce::MidiBuffer& out, int pos)
{
    const int sounding = juce::jlimit (0, 127, note + 12 * settings.octave);
    const int previous = soundingNote;

    if (bendActive())
        sendBend (bendOffset (smoothedMidi - (float) note, true), out, pos, true);
    else if (lastBend != 8192)
        sendBend (0.0f, out, pos, true);

    // Neue Note vor dem Note-Off der alten: Legato für Mono-Synths
    out.addEvent (juce::MidiMessage::noteOn (settings.channel, sounding, (juce::uint8) velocityFor (levelDb)), pos);

    if (previous >= 0 && previous != sounding)
        out.addEvent (juce::MidiMessage::noteOff (settings.channel, previous), pos);

    activeNote = note;
    soundingNote = sounding;
    displayNote = sounding;
}

void LiveNoteEngine::stopNote (juce::MidiBuffer& out, int pos)
{
    if (soundingNote >= 0)
        out.addEvent (juce::MidiMessage::noteOff (settings.channel, soundingNote), pos);

    if (lastBend != 8192)
        sendBend (0.0f, out, pos, true);

    activeNote = soundingNote = -1;
    displayNote = -1;
    changeCounter = 0;
    changeCandidate = -1;
}

void LiveNoteEngine::releaseNote (juce::MidiBuffer& out, int samplePosition)
{
    stopNote (out, samplePosition);
    onCounter = 0;
    historyCount = 0;
}

void LiveNoteEngine::sendBend (float offsetSemitones, juce::MidiBuffer& out, int pos, bool force)
{
    const int value = juce::jlimit (0, 16383, 8192 + (int) std::lround (offsetSemitones / 2.0f * 8191.0f));

    if (force || std::abs (value - lastBend) >= 24)
    {
        out.addEvent (juce::MidiMessage::pitchWheel (settings.channel, value), pos);
        lastBend = value;
    }
}

void LiveNoteEngine::handleFrame (const PitchFrame& frame, int pos, juce::MidiBuffer& out)
{
    const bool active = activeNote >= 0;
    const float gate = active ? settings.gateDb - 6.0f : settings.gateDb;
    const float maxAperiodicity = active ? 0.35f : 0.2f;
    const bool voiced = frame.frequency > 0.0f && frame.levelDb > gate && frame.aperiodicity < maxAperiodicity;

    displayLevelDb = frame.levelDb;
    displayFrequency = voiced ? frame.frequency : 0.0f;

    if (! voiced)
    {
        historyCount = 0;
        onCounter = 0;
        changeCounter = 0;

        if (active && ++offCounter >= offFrames)
            stopNote (out, pos);

        return;
    }

    offCounter = 0;

    history[historyPos] = frequencyToMidi (frame.frequency);
    historyPos = (historyPos + 1) % historySize;
    historyCount = std::min (historyCount + 1, historySize);

    const float midi = medianOfHistory();
    smoothedMidi = historyCount == 1 ? midi : smoothedMidi * 0.5f + midi * 0.5f;

    if (! active)
    {
        // Note-On erst, wenn die letzten Werte auf demselben Halbton liegen
        float lo = 1000.0f, hi = -1000.0f;
        const int n = std::min (historyCount, onFrames);
        for (int i = 0; i < n; ++i)
        {
            const float v = history[(historyPos - 1 - i + historySize) % historySize];
            lo = std::min (lo, v);
            hi = std::max (hi, v);
        }

        if (historyCount >= onFrames && hi - lo < 0.6f)
            startNote (chooseNote (midi), frame.levelDb, out, pos);

        return;
    }

    // Laufende Note: nur wechseln, wenn die Tonhöhe deutlich und eine Weile woanders liegt
    if (std::abs (midi - (float) activeNote) > 0.5f + hysteresis)
    {
        const int candidate = chooseNote (midi);

        if (candidate != activeNote)
        {
            if (candidate == changeCandidate)
                ++changeCounter;
            else
            {
                changeCandidate = candidate;
                changeCounter = 1;
            }

            if (changeCounter >= changeFrames)
            {
                changeCounter = 0;
                changeCandidate = -1;
                startNote (candidate, frame.levelDb, out, pos);
                return;
            }
        }
    }
    else
    {
        changeCounter = 0;
        changeCandidate = -1;
    }

    if (bendActive())
        sendBend (bendOffset (smoothedMidi - (float) activeNote, false), out, pos, false);
}
}
