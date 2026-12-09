#pragma once

/*
    Eingebauter kleiner Synth ("Kolibri-Flöte"), damit sofort etwas klingt, auch ohne geladenes Instrument.
    Weiche Mischung aus Sinus und Dreieck, sanfte Hüllkurve, Pitch-Bend ±2 Halbtöne.
*/

#include <juce_audio_basics/juce_audio_basics.h>

namespace hb
{
class BuiltInSynth
{
public:
    /** pad = weiches Pad ("Waben-Pad" der Biene): langsamer Einsatz, langer Ausklang, zwei verstimmte Stimmen. */
    explicit BuiltInSynth (bool pad = false)
    {
        // Pad: langer Ausklang, Akkorde mit bis zu 5 Tönen wechseln schnell -> genug Stimmen, damit nie ein
        // gehaltener Akkordton gestohlen wird
        for (int i = 0; i < (pad ? 32 : 8); ++i)
            synth.addVoice (new Voice (pad));
        synth.addSound (new Sound());
    }

    void prepare (double sampleRate)
    {
        synth.setCurrentPlaybackSampleRate (sampleRate);
        for (int i = 0; i < synth.getNumVoices(); ++i)
            if (auto* v = dynamic_cast<Voice*> (synth.getVoice (i)))
                v->prepare (sampleRate);
    }

    void render (juce::AudioBuffer<float>& buffer, const juce::MidiBuffer& midi, int numSamples)
    {
        synth.renderNextBlock (buffer, midi, 0, numSamples);
    }

    void allNotesOff() { synth.allNotesOff (0, false); }

private:
    struct Sound : juce::SynthesiserSound
    {
        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    struct Voice : juce::SynthesiserVoice
    {
        explicit Voice (bool isPad) : pad (isPad) {}

        void prepare (double sr)
        {
            adsr.setSampleRate (sr);
            adsr.setParameters (pad ? juce::ADSR::Parameters { 0.09f, 0.6f, 0.8f, 0.55f }
                                    : juce::ADSR::Parameters { 0.012f, 0.25f, 0.75f, 0.18f });
        }

        bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

        void startNote (int note, float velocity, juce::SynthesiserSound*, int pitchWheel) override
        {
            midiNote = note;
            level = (pad ? 0.05f : 0.08f) + (pad ? 0.09f : 0.17f) * velocity;
            bend = bendFromWheel (pitchWheel);
            phase = 0.0;
            lowpass = 0.0f;
            adsr.noteOn();
        }

        void stopNote (float, bool allowTailOff) override
        {
            if (allowTailOff)
                adsr.noteOff();
            else
            {
                adsr.reset();
                clearCurrentNote();
            }
        }

        void pitchWheelMoved (int value) override   { bend = bendFromWheel (value); }
        void controllerMoved (int, int) override    {}

        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
        {
            if (! isVoiceActive())
                return;

            const double sr = getSampleRate();
            const double freq = 440.0 * std::pow (2.0, (midiNote + bend - 69.0) / 12.0);
            const double inc = freq / sr;
            const float smoothing = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * std::min (6000.0, freq * 5.0) / sr));

            for (int i = 0; i < num; ++i)
            {
                const float p = (float) phase;
                const float sine = std::sin (juce::MathConstants<float>::twoPi * p);
                const float tri = 4.0f * std::abs (p - 0.5f) - 1.0f;
                const float breath = 0.004f * ((float) random.nextFloat() - 0.5f);
                float raw = 0.7f * sine + 0.3f * tri + breath;
                if (pad)
                {
                    // zweite, leicht verstimmte Stimme (Schwebung) für ein weiches Pad
                    const float p2 = (float) phase2;
                    const float tri2 = 4.0f * std::abs (p2 - 0.5f) - 1.0f;
                    raw = 0.45f * tri + 0.45f * tri2 + 0.2f * sine;
                    phase2 += inc * 1.0046;
                    if (phase2 >= 1.0) phase2 -= 1.0;
                }
                lowpass += smoothing * (raw - lowpass);

                const float v = lowpass * level * adsr.getNextSample();
                for (int ch = 0; ch < out.getNumChannels(); ++ch)
                    out.addSample (ch, start + i, v);

                phase += inc;
                if (phase >= 1.0) phase -= 1.0;
            }

            if (! adsr.isActive())
                clearCurrentNote();
        }

        static float bendFromWheel (int value) { return (float) (value - 8192) / 8192.0f * 2.0f; }

        juce::ADSR adsr;
        juce::Random random;
        bool pad = false;
        int midiNote = 60;
        float level = 0.2f, bend = 0.0f, lowpass = 0.0f;
        double phase = 0.0, phase2 = 0.0;
    };

    juce::Synthesiser synth;
};
}
