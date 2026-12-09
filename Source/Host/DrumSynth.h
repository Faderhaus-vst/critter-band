#pragma once

/*
    Eingebautes Schlagzeug "Teich-Kit" des Froschs: Kick, Snare und Hi-Hat, synthetisch (kein Sample).
    Welche Note was spielt, kommt aus den Drum-Noten der App (Standard GM 36/38/42); GM-Nachbarn klingen mit
    (35 Kick, 37/39/40 Snare, 44/46 Hi-Hat).
*/

#include <juce_audio_basics/juce_audio_basics.h>

namespace hb
{
class DrumSynth
{
public:
    void prepare (double sampleRate) { sr = sampleRate > 0.0 ? sampleRate : 48000.0; for (auto& v : voices) v = {}; }
    void setNotes (int kick, int snare, int hat) noexcept { kickNote = kick; snareNote = snare; hatNote = hat; }
    void allNotesOff() { for (auto& v : voices) v = {}; }

    void render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int numSamples)
    {
        int pos = 0;
        for (const auto meta : midi)
        {
            renderRange (buffer, pos, juce::jlimit (pos, numSamples, meta.samplePosition));
            pos = juce::jlimit (0, numSamples, meta.samplePosition);
            const auto m = meta.getMessage();
            if (m.isNoteOn())
                trigger (soundFor (m.getNoteNumber()), m.getFloatVelocity());
        }
        renderRange (buffer, pos, numSamples);
    }

private:
    enum { kick = 0, snare, hat, none };

    struct Voice
    {
        int sound = none;
        double t = 0.0, phase = 0.0;
        float gain = 0.0f, hp = 0.0f, lastNoise = 0.0f;
    };

    int soundFor (int note) const noexcept
    {
        if (note == kickNote || note == 35 || note == 36) return kick;
        if (note == snareNote || note == 37 || note == 38 || note == 39 || note == 40) return snare;
        if (note == hatNote || note == 42 || note == 44 || note == 46) return hat;
        return none;
    }

    void trigger (int sound, float velocity)
    {
        if (sound == none)
            return;
        auto& v = voices[(size_t) (next++ % (int) voices.size())];
        v = {};
        v.sound = sound;
        v.gain = 0.25f + 0.55f * velocity;
    }

    void renderRange (juce::AudioBuffer<float>& buffer, int from, int to)
    {
        const double dt = 1.0 / sr;
        for (auto& v : voices)
        {
            if (v.sound == none)
                continue;
            for (int i = from; i < to; ++i)
            {
                float s = 0.0f;
                const float noise = random.nextFloat() * 2.0f - 1.0f;
                if (v.sound == kick)
                {
                    const double f = 48.0 + 110.0 * std::exp (-v.t * 28.0);
                    v.phase += f * dt;
                    s = (float) std::sin (juce::MathConstants<double>::twoPi * v.phase) * (float) std::exp (-v.t * 7.0);
                    if (v.t > 0.6) v.sound = none;
                }
                else if (v.sound == snare)
                {
                    v.phase += 185.0 * dt;
                    const float tone = (float) std::sin (juce::MathConstants<double>::twoPi * v.phase) * (float) std::exp (-v.t * 22.0);
                    s = 0.45f * tone + 0.55f * noise * (float) std::exp (-v.t * 16.0);
                    if (v.t > 0.35) v.sound = none;
                }
                else
                {
                    v.hp = 0.92f * (v.hp + noise - v.lastNoise);   // Hochpass: nur das Zischen
                    v.lastNoise = noise;
                    s = 0.6f * v.hp * (float) std::exp (-v.t * 45.0);
                    if (v.t > 0.15) v.sound = none;
                }
                s *= v.gain * 0.5f;
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    buffer.addSample (ch, i, s);
                v.t += dt;
                if (v.sound == none)
                    break;
            }
        }
    }

    double sr = 48000.0;
    int kickNote = 36, snareNote = 38, hatNote = 42, next = 0;
    std::array<Voice, 8> voices {};
    juce::Random random;
};
}
