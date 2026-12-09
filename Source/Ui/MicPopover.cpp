#include "MicPopover.h"
#include "../Dsp/Yin.h"

using namespace juce;

namespace cb
{
namespace
{
    float percentile (std::vector<float> v, float p)
    {
        if (v.empty())
            return -140.0f;
        std::sort (v.begin(), v.end());
        const auto i = (size_t) jlimit (0, (int) v.size() - 1, (int) std::lround (p * (float) (v.size() - 1)));
        return v[i];
    }

    constexpr double quietSeconds = 2.0, voiceSeconds = 3.0;
    constexpr float meterLo = -70.0f, meterHi = 0.0f;
}

MicCalibration MicCalibration::compute (std::vector<float> quietLevels, std::vector<float> voiceLevels, std::vector<float> freqs)
{
    MicCalibration c;
    c.noiseDb = percentile (quietLevels, 0.9f);
    c.voiceDb = percentile (voiceLevels, 0.7f);
    if (voiceLevels.empty() || c.voiceDb < c.noiseDb + 9.0f || c.voiceDb < -65.0f)
        return c;   // Stimme kaum lauter als die Stille: zu leise, nichts ändern

    const float span = c.voiceDb - c.noiseDb;
    // Schwelle zwischen Rauschen und Stimme: Singen eher empfindlich (leise Töne zählen), Beatbox etwas höher
    c.gateDb = jlimit (-70.0f, -20.0f, std::round ((c.noiseDb + jmax (6.0f, span * 0.35f)) * 2.0f) / 2.0f);
    c.beatGateDb = jlimit (-70.0f, -15.0f, std::round ((c.noiseDb + jmax (8.0f, span * 0.5f)) * 2.0f) / 2.0f);

    if (freqs.size() >= 8)
    {
        const float low = percentile (freqs, 0.15f);   // tiefere Töne der Stimme, Ausreißer nicht mitgezählt
        c.range = low < 100.0f ? 0 : low < 165.0f ? 1 : 2;
    }
    c.ok = true;
    return c;
}

//==============================================================================
void MicButton::setLevel (float db, float g)
{
    if (std::abs (db - level) < 0.5f && std::abs (g - gate) < 0.1f)
        return;
    level = db;
    gate = g;
    repaint();
}

void MicButton::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const auto& st = style (animal);
    if (open)
    {
        g.setColour (st.soft);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (st.soft.darker (0.08f));
        g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
    }
    else
        drawKey (g, r, hover, down);
    drawIcon (g, Icon::mic, r.withSizeKeepingCentre (18.0f, 18.0f).translated (-1.0f, 0.0f), colour::keyText);
    const bool above = level > gate;
    const auto led = level > -90.0f ? (above ? colour::live : theme::pick (Colour (0xffb7bdc5), Colour (0xff6d7076))) : colour::toggleOff;
    drawLed (g, { r.getRight() - 9.0f, r.getBottom() - 9.0f }, 6.0f, led, above);
}

//==============================================================================
MicPopover::MicPopover (HummingbirdProcessor& p, Animal a) : processor (p), animal (a)
{
    auto& params = processor.params;
    calibrate.setAnimal (a);
    calibrate.setTooltipKey ("cb.mic.calibrate.tip");
    calibrate.onClick = [this] { start(); };

    range.setAnimal (a);
    range.setStyle (8.0f, 3.0f, 12.5f);
    range.attach (*params.getParameter ("range"));
    range.setTooltipKey ("cb.range.tip");

    for (auto* k : { &gate, &steady, &beatGate })
        k->setAnimal (a);
    gate.attach (params, "gate");
    gate.format = [] (double v) { return signedText (v, 0, false) + " dB"; };
    gate.setTooltip (pb::tr ("hb.knob.gate.tip"));
    steady.attach (params, "stability");
    steady.format = [] (double v) { return String (roundToInt (v)) + " %"; };
    beatGate.attach (params, "beatGate");
    beatGate.format = [] (double v) { return signedText (v, 0, false) + " dB"; };
    beatGate.setTooltip (pb::tr ("cb.frog.gate.tip"));
    beatDynamic.setAnimal (a);
    beatDynamic.attach (*params.getParameter ("beatDynamic"));

    for (Component* c : std::initializer_list<Component*> { &calibrate, &range, &gate, &steady, &beatGate, &beatDynamic })
        addAndMakeVisible (c);

    setSize (340 + 2 * shadowMargin, 398 + 2 * shadowMargin);
    startTimerHz (30);
}

MicPopover::~MicPopover()
{
    processor.setCalibrating (false);
}

void MicPopover::setParam (const char* id, float value)
{
    if (auto* p = processor.params.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void MicPopover::start()
{
    quietLevels.clear();
    voiceLevels.clear();
    freqs.clear();
    step = Step::quiet;
    stepStart = Time::getMillisecondCounterHiRes() / 1000.0;
    processor.setCalibrating (true);
    calibrate.setEnabled (false);
    repaint();
}

void MicPopover::finish()
{
    processor.setCalibrating (false);
    result = MicCalibration::compute (quietLevels, voiceLevels, freqs);
    if (result.ok)
    {
        setParam ("gate", result.gateDb);
        setParam ("beatGate", result.beatGateDb);
        if (result.range >= 0)
            setParam ("range", (float) result.range);
        processor.uiState.setProperty ("micCalibrated", Time::getCurrentTime().toISO8601 (true), nullptr);
    }
    step = result.ok ? Step::done : Step::failed;
    calibrate.setEnabled (true);
    calibrate.setTextKey (result.ok ? "cb.mic.again" : "cb.mic.calibrate");
    repaint();
}

void MicPopover::timerCallback()
{
    const float level = processor.getInputLevelDb();
    shownLevel = level > shownLevel ? level : shownLevel - 1.2f;   // schnell hoch, langsam runter

    if (step == Step::quiet || step == Step::voice)
    {
        const double now = Time::getMillisecondCounterHiRes() / 1000.0;
        if (step == Step::quiet)
        {
            quietLevels.push_back (level);
            if (now - stepStart >= quietSeconds)
            {
                step = Step::voice;
                stepStart = now;
            }
        }
        else
        {
            voiceLevels.push_back (level);
            if (const float f = processor.getCalibrationFrequency(); f > 0.0f)
                freqs.push_back (f);
            if (now - stepStart >= voiceSeconds)
                finish();
        }
    }
    repaint();
}

Rectangle<float> MicPopover::meterArea() const
{
    const auto c = contentArea().toFloat();
    return { c.getX() + 4.0f, c.getY() + 30.0f, c.getWidth() - 8.0f, 12.0f };
}

void MicPopover::resized()
{
    auto c = contentArea();
    c.removeFromTop (30 + 12 + 22);   // Titel, Pegel, Schwellen-Beschriftung
    calibrateTop = c.getY();
    c.removeFromTop (44);             // Text + Fortschritt
    calibrate.setBounds (c.removeFromTop (34));
    c.removeFromTop (14);
    manualTop = c.getY();
    c.removeFromTop (18);
    range.setBounds (c.removeFromTop (32));
    c.removeFromTop (12);
    auto knobs = c.removeFromTop (92);
    const int w = knobs.getWidth() / 3;
    gate.setBounds (knobs.removeFromLeft (w));
    steady.setBounds (knobs.removeFromLeft (w));
    beatGate.setBounds (knobs);
    c.removeFromTop (10);
    beatDynamic.setBounds (c.removeFromTop (26).withTrimmedLeft (4));
}

void MicPopover::paint (Graphics& g)
{
    PopoverPanel::paint (g);
    const auto c = contentArea().toFloat();
    const auto& st = style (animal);

    g.setColour (colour::muted);
    g.setFont (font (11.5f, Weight::bold));
    g.drawText (pb::tr ("cb.mic.title"), Rectangle<float> (c.getX() + 4.0f, c.getY(), 200.0f, 18.0f), Justification::centredLeft, false);
    g.setColour (colour::text);
    g.setFont (numberFont (11.5f, Weight::bold));
    g.drawText (shownLevel > -90.0f ? dbText (shownLevel) : String::fromUTF8 ("\xe2\x88\x92\xe2\x88\x9e dB"),
                Rectangle<float> (c.getRight() - 120.0f, c.getY(), 116.0f, 18.0f), Justification::centredRight, false);

    // Pegel mit den beiden Schwellen
    const auto meter = meterArea();
    const auto xFor = [&meter] (float db) { return meter.getX() + meter.getWidth() * jlimit (0.0f, 1.0f, (db - meterLo) / (meterHi - meterLo)); };
    g.setColour (colour::track);
    g.fillRoundedRectangle (meter, 6.0f);
    const float gateDb = processor.params.getRawParameterValue ("gate")->load();
    const float beatDb = processor.params.getRawParameterValue ("beatGate")->load();
    if (shownLevel > meterLo)
    {
        g.setColour (shownLevel > gateDb ? st.accent : colour::ledOff);
        g.fillRoundedRectangle (meter.withRight (xFor (shownLevel)), 6.0f);
    }
    g.setFont (font (10.5f, Weight::semiBold));
    Rectangle<float> previousLabel;
    for (auto [db, key, row] : { std::tuple<float, const char*, int> { gateDb, "cb.mic.markSing", 0 }, { beatDb, "cb.mic.markBeat", 1 } })
    {
        const float x = xFor (db);
        g.setColour (colour::text);
        g.fillRect (x - 1.0f, meter.getY() - 3.0f, 2.0f, meter.getHeight() + 6.0f);
        g.setColour (colour::muted);
        const auto label = pb::tr (key);
        const float tw = GlyphArrangement::getStringWidth (font (10.5f, Weight::semiBold), label) + 4.0f;
        auto labelArea = Rectangle<float> (jlimit (meter.getX(), meter.getRight() - tw, x - tw * 0.5f), meter.getBottom() + 4.0f, tw, 14.0f);
        if (row > 0 && labelArea.intersects (previousLabel))   // Schwellen nah beieinander: Beschriftung daneben
            labelArea.setX (jmin (meter.getRight() - tw, previousLabel.getRight() + 4.0f));
        g.drawText (label, labelArea, Justification::centred, false);
        previousLabel = labelArea;
    }

    // Kalibrieren: Anleitung bzw. Schritt, Fortschritt, Ergebnis
    const auto info = Rectangle<float> (c.getX() + 4.0f, (float) calibrateTop, c.getWidth() - 8.0f, 30.0f);
    String text;
    Colour textColour = colour::muted;
    float progress = -1.0f;
    const double now = Time::getMillisecondCounterHiRes() / 1000.0;
    switch (step)
    {
        case Step::idle:   text = pb::tr (animal == Animal::frog ? "cb.mic.hintBeat" : "cb.mic.hint"); break;
        case Step::quiet:  text = pb::tr ("cb.mic.quiet"); textColour = colour::text; progress = (float) ((now - stepStart) / quietSeconds); break;
        case Step::voice:  text = pb::tr (animal == Animal::frog ? "cb.mic.voiceBeat" : "cb.mic.voice"); textColour = colour::text;
                           progress = (float) ((now - stepStart) / voiceSeconds); break;
        case Step::done:
        {
            static const char* ranges[3] = { "hb.range.low", "hb.range.mid", "hb.range.high" };
            text = pb::tr ("cb.mic.done", signedText (result.gateDb, 0, false) + " dB", signedText (result.beatGateDb, 0, false) + " dB")
                 + (result.range >= 0 ? String::fromUTF8 (" \xc2\xb7 ") + pb::tr (ranges[result.range]) : String());
            textColour = colour::newText;
            break;
        }
        case Step::failed: text = pb::tr ("cb.mic.failed"); textColour = colour::record; break;
    }
    g.setColour (textColour);
    g.setFont (font (12.0f, Weight::semiBold));
    g.drawFittedText (text, info.toNearestInt(), Justification::centredLeft, 2);
    if (progress >= 0.0f)
    {
        const auto bar = Rectangle<float> (info.getX(), info.getBottom() + 6.0f, info.getWidth(), 5.0f);
        g.setColour (colour::track);
        g.fillRoundedRectangle (bar, 2.5f);
        g.setColour (step == Step::quiet ? colour::ledOff : st.accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, progress)), 2.5f);
    }

    // Trennlinie, Abschnitt "Von Hand"
    g.setColour (colour::cardBorder);
    g.fillRect (c.getX(), (float) manualTop - 7.0f, c.getWidth(), 1.0f);
    g.setColour (colour::muted);
    g.setFont (font (11.5f, Weight::bold));
    g.drawText (pb::tr ("cb.mic.manual"), Rectangle<float> (c.getX() + 4.0f, (float) manualTop, 200.0f, 16.0f), Justification::centredLeft, false);
    g.setFont (font (11.0f, Weight::semiBold));
    g.drawText (pb::tr ("cb.mic.saved"), Rectangle<float> (c.getX() + 4.0f, c.getBottom() - 14.0f, c.getWidth() - 8.0f, 14.0f), Justification::centredLeft, false);
}
}
