#include "BeatboxDetector.h"
#include <cmath>

namespace hb
{
namespace beatbox
{
const char* const* soundNames()
{
    static const char* names[] = { "hb.beat.kick", "hb.beat.snare", "hb.beat.hihat" };
    return names;
}

juce::String Profile::toString() const
{
    juce::StringArray parts;
    for (int s = 0; s < numSounds; ++s)
    {
        juce::String p (count[(size_t) s]);
        for (float f : centre[(size_t) s])
            p << ":" << juce::String (f, 4);
        parts.add (p);
    }
    return parts.joinIntoString (";");
}

Profile Profile::fromString (const juce::String& text)
{
    Profile p;
    const auto parts = juce::StringArray::fromTokens (text, ";", {});
    for (int s = 0; s < juce::jmin ((int) numSounds, parts.size()); ++s)
    {
        const auto values = juce::StringArray::fromTokens (parts[s], ":", {});
        if (values.size() != numFeatures + 1)
            continue;
        p.count[(size_t) s] = juce::jmax (0, values[0].getIntValue());
        for (int f = 0; f < numFeatures; ++f)
            p.centre[(size_t) s][(size_t) f] = values[f + 1].getFloatValue();
    }
    return p;
}
}

//==============================================================================
void BeatboxDetector::Biquad::setLowPass (double sr, double f, double q)
{
    const double w = juce::MathConstants<double>::twoPi * f / sr, cs = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = (float) ((1.0 - cs) * 0.5 / a0); b1 = (float) ((1.0 - cs) / a0); b2 = b0;
    a1 = (float) (-2.0 * cs / a0); a2 = (float) ((1.0 - alpha) / a0);
}

void BeatboxDetector::Biquad::setHighPass (double sr, double f, double q)
{
    const double w = juce::MathConstants<double>::twoPi * f / sr, cs = std::cos (w), alpha = std::sin (w) / (2.0 * q);
    const double a0 = 1.0 + alpha;
    b0 = (float) ((1.0 + cs) * 0.5 / a0); b1 = (float) (-(1.0 + cs) / a0); b2 = b0;
    a1 = (float) (-2.0 * cs / a0); a2 = (float) ((1.0 - alpha) / a0);
}

void BeatboxDetector::prepare (double sr)
{
    sampleRate = sr > 0.0 ? sr : 48000.0;
    const double nyquistSafe = sampleRate * 0.45;

    dcBlock.setHighPass (sampleRate, 30.0, 0.707);
    lowLp.setLowPass (sampleRate, 200.0, 0.707);
    midHp.setHighPass (sampleRate, 300.0, 0.707);
    midLp.setLowPass (sampleRate, 3000.0, 0.707);
    highHp.setHighPass (sampleRate, std::min (5000.0, nyquistSafe), 0.707);

    fastAttack = (float) std::exp (-1.0 / (0.0003 * sampleRate));
    fastRelease = (float) std::exp (-1.0 / (0.015 * sampleRate));
    slowCoeff = (float) std::exp (-1.0 / (0.060 * sampleRate));
    refractorySamples = (int) (0.070 * sampleRate);
    windowSamples = (int) (windowSeconds * sampleRate);
    noteLengthSamples = (int) (0.060 * sampleRate);
    reset();
}

void BeatboxDetector::setSettings (const BeatboxSettings& s) noexcept
{
    settings = s;
    settings.channel = juce::jlimit (1, 16, settings.channel);
    for (auto& n : settings.notes)
        n = juce::jlimit (0, 127, n);
}

void BeatboxDetector::reset() noexcept
{
    for (auto* f : { &dcBlock, &lowLp, &midHp, &midLp, &highHp })
        f->reset();
    fastEnv = slowEnv = 0.0f;
    refractory = 0;
    collecting = false;
    lastSample = 0.0f;
}

void BeatboxDetector::setProfile (const beatbox::Profile& p)
{
    const juce::SpinLock::ScopedLockType sl (profileLock);
    profile = p;
}

beatbox::Profile BeatboxDetector::getProfile() const
{
    const juce::SpinLock::ScopedLockType sl (const_cast<juce::SpinLock&> (profileLock));
    return profile;
}

void BeatboxDetector::clearProfile()
{
    setProfile ({});
}

int BeatboxDetector::classify (const beatbox::Features& f) const noexcept
{
    const juce::SpinLock::ScopedTryLockType sl (const_cast<juce::SpinLock&> (profileLock));
    if (sl.isLocked() && profile.isComplete())
    {
        int best = 0;
        float bestDistance = 1.0e9f;
        for (int s = 0; s < beatbox::numSounds; ++s)
        {
            float d = 0.0f;
            for (int i = 0; i < beatbox::numFeatures; ++i)
            {
                const float diff = f[(size_t) i] - profile.centre[(size_t) s][(size_t) i];
                d += diff * diff;
            }
            if (d < bestDistance) { bestDistance = d; best = s; }
        }
        return best;
    }

    // feste Regeln: Anteil der Energie über 5 kHz, unter 200 Hz
    const float low = f[0], high = f[2];
    if (high > 0.35f) return beatbox::hihat;
    if (low > 0.45f)  return beatbox::kick;
    return beatbox::snare;
}

void BeatboxDetector::finishHit (int pos, juce::MidiBuffer& out)
{
    collecting = false;
    const double total = eAll > 1.0e-12 ? eAll : 1.0e-12;
    const beatbox::Features f { (float) (eLow / total), (float) (eMid / total), (float) (eHigh / total),
                                (float) zeroCrossings / (float) juce::jmax (1, windowSamples) * 2.0f };

    int sound;
    const int learning = learnSound;
    if (learning >= 0 && learning < beatbox::numSounds)
    {
        sound = learning;
        const juce::SpinLock::ScopedTryLockType sl (profileLock);
        if (sl.isLocked())
        {
            auto& c = profile.centre[(size_t) sound];
            auto& n = profile.count[(size_t) sound];
            n = juce::jmin (n + 1, 50);
            for (int i = 0; i < beatbox::numFeatures; ++i)
                c[(size_t) i] += (f[(size_t) i] - c[(size_t) i]) / (float) n;
            learnedHits = learnedHits + 1;
        }
    }
    else
        sound = classify (f);

    // Anschlag: Spitzenpegel -40 .. 0 dBFS -> 30 .. 127
    const float db = juce::Decibels::gainToDecibels (peak, -100.0f);
    const int velocity = settings.dynamicVelocity ? juce::jlimit (1, 127, juce::roundToInt (30.0f + (db + 40.0f) / 40.0f * 97.0f)) : 110;

    if (soundingNote >= 0)
        out.addEvent (juce::MidiMessage::noteOff (settings.channel, soundingNote), pos);

    soundingNote = settings.notes[(size_t) sound];
    out.addEvent (juce::MidiMessage::noteOn (settings.channel, soundingNote, (juce::uint8) velocity), pos);
    noteOffLeft = noteLengthSamples;

    lastSound = sound;
    lastVelocity = (float) velocity / 127.0f;
    hitCounter = hitCounter + 1;
}

void BeatboxDetector::process (const float* mono, int numSamples, juce::MidiBuffer& out)
{
    const float gate = juce::Decibels::decibelsToGain (settings.gateDb);
    float blockPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        const float x = dcBlock.process (mono[i]);
        const float a = std::abs (x);
        blockPeak = std::max (blockPeak, a);

        const float lo = lowLp.process (x);
        const float mid = midLp.process (midHp.process (x));
        const float hi = highHp.process (x);

        // Hüllkurven
        fastEnv = a > fastEnv ? a + (fastEnv - a) * fastAttack : a + (fastEnv - a) * fastRelease;
        slowEnv = fastEnv + (slowEnv - fastEnv) * slowCoeff;

        if (refractory > 0)
            --refractory;

        if (! collecting && refractory == 0 && fastEnv > gate && fastEnv > slowEnv * 2.8f)
        {
            collecting = true;
            windowLeft = windowSamples;
            eLow = eMid = eHigh = eAll = 0.0;
            zeroCrossings = 0;
            peak = 0.0f;
            refractory = refractorySamples;
        }

        if (collecting)
        {
            eLow += (double) lo * lo;
            eMid += (double) mid * mid;
            eHigh += (double) hi * hi;
            eAll += (double) x * x;
            if ((x >= 0.0f) != (lastSample >= 0.0f))
                ++zeroCrossings;
            peak = std::max (peak, a);

            if (--windowLeft <= 0)
                finishHit (i, out);
        }

        if (noteOffLeft > 0 && --noteOffLeft == 0 && soundingNote >= 0)
        {
            out.addEvent (juce::MidiMessage::noteOff (settings.channel, soundingNote), i);
            soundingNote = -1;
        }

        lastSample = x;
    }

    levelDisplay = std::max (blockPeak, levelDisplay * 0.8f);
    displayLevelDb = juce::Decibels::gainToDecibels (levelDisplay, -140.0f);
}

void BeatboxDetector::releaseAll (juce::MidiBuffer& out, int pos)
{
    if (soundingNote >= 0)
        out.addEvent (juce::MidiMessage::noteOff (settings.channel, soundingNote), pos);
    soundingNote = -1;
    noteOffLeft = 0;
    collecting = false;
}
}
