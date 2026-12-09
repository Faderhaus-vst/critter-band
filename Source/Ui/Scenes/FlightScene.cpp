#include "FlightScene.h"
#include "Critter.h"
#include "Scales.h"
#include "LiveKeyboard.h"

using namespace juce;

namespace cb
{
namespace
{
    constexpr float designWidth = 656.0f;   // Szenenbreite im Entwurf (Fenster 1060 x 720)
    constexpr float birdX = 470.0f;         // linke Kante der Kolibri-Box im Entwurf

    /** CSS cubic-bezier(x1,y1,x2,y2) an der Stelle t (0..1). */
    float cubicBezier (float x1, float y1, float x2, float y2, float t)
    {
        if (t <= 0.0f) return 0.0f;
        if (t >= 1.0f) return 1.0f;
        const auto bz = [] (float a, float b, float u) { return 3.0f * a * u * (1 - u) * (1 - u) + 3.0f * b * u * u * (1 - u) + u * u * u; };
        float lo = 0.0f, hi = 1.0f, u = t;
        for (int i = 0; i < 24; ++i)
        {
            u = 0.5f * (lo + hi);
            if (bz (x1, x2, u) < t) lo = u; else hi = u;
        }
        return bz (y1, y2, u);
    }

    const Path& svg (const char* d)
    {
        static std::map<const char*, Path> cache;
        auto it = cache.find (d);
        if (it == cache.end())
            it = cache.emplace (d, Drawable::parseSVGPath (d)).first;
        return it->second;
    }

    /** Blume wie im Entwurf (SVG 150 x 120, rechts unten). */
    void drawFlower (Graphics& g, Rectangle<float> box)
    {
        const auto t = AffineTransform::translation (box.getX(), box.getY());
        Path stem;
        stem.startNewSubPath (92.0f, 120.0f);
        stem.cubicTo (90.0f, 92.0f, 96.0f, 70.0f, 108.0f, 52.0f);
        g.setColour (Colour (0xff3e9f6e));
        g.strokePath (stem, PathStrokeType (3.0f), t);

        const auto fill = [&] (const char* d, uint32 c) { g.setColour (Colour (c)); g.fillPath (svg (d), t); };
        fill ("M100 86C86 78 76 80 68 90C82 94 92 92 100 86Z", 0xff5fc48d);
        fill ("M106 52C96 36 100 22 112 14C122 26 120 42 106 52Z", 0xfff0427e);
        fill ("M108 52C116 34 132 30 144 36C136 50 122 56 108 52Z", 0xfff57aa4);
        fill ("M106 52C92 46 84 34 88 20C102 24 108 36 106 52Z", 0xffe0457f);
        g.setColour (Colour (0xffe0a526));
        g.fillEllipse (box.getX() + 104.0f, box.getY() + 46.0f, 8.0f, 8.0f);
    }
}

FlightScene::FlightScene()
{
    setOpaque (false);
    setInterceptsMouseClicks (false, false);
}

void FlightScene::setKey (int newRoot, int scaleType)
{
    if (newRoot == root && scaleType == scale)
        return;
    root = newRoot;
    scale = scaleType;
    repaint();
}

void FlightScene::setNote (int midiNote)
{
    midiNote = midiNote < 0 ? -1 : midiNote;
    if (midiNote == note)
        return;

    const int before = note;
    note = midiNote;
    if (note >= 0)
        shownNote = note;

    // Neigung je Richtung (Entwurf: hoch -12°, runter +10°); bleibt bis zum nächsten Wechsel/zur Ruhe
    if (before >= 0 && note >= 0)
        tiltTarget = note > before ? -12.0f : (note < before ? 10.0f : 0.0f);
    else
        tiltTarget = 0.0f;
    tiltSince = now;

    startMove (now);
}

float FlightScene::targetYFraction() const
{
    if (note < 0)
        return 0.683f;   // Ruhe: tiefer (Entwurf Y(57)+13 % bei C4..C6)
    const float lo = window.low(), hi = window.high();
    return jlimit (0.0f, 0.95f, (3.4f + (hi - (float) note) / (hi - lo) * 83.0f) / 100.0f);
}

void FlightScene::startMove (double t)
{
    yFrom = yNow;
    yTo = targetYFraction();
    moveStart = t;
    if (! yInit)
    {
        yFrom = yNow = yTo;
        yInit = true;
    }
}

float FlightScene::laneY (float n) const
{
    const float lo = window.low(), hi = window.high();
    return (3.4f + (hi - n) / (hi - lo) * 83.0f) / 100.0f * (float) getHeight();
}

int FlightScene::histAt (int age) const
{
    if (age < 0 || age >= histCount)
        return -1;
    return hist[(size_t) ((histHead - 1 - age + trailLength * 2) % trailLength)];
}

void FlightScene::tick (double t)
{
    if (lastTime < 0.0)
    {
        lastTime = t;
        lastStep = t;
        if (! yInit)
            startMove (t);
    }
    const float dt = (float) jlimit (0.0, 0.1, t - lastTime);
    lastTime = now = t;

    // Tonbereich folgt dem Gesang; das Ziel des Kolibris wandert mit
    window.update ((float) note, (float) note, t);
    yTo = targetYFraction();

    // Höhe: ease-out 160 ms
    yNow = yFrom + (yTo - yFrom) * cubicBezier (0.0f, 0.0f, 0.58f, 1.0f, (float) ((t - moveStart) / 0.16));

    // Spur: alle 95 ms ein Schritt
    while (t - lastStep >= stepSeconds)
    {
        lastStep += stepSeconds;
        if (t - lastStep > 1.0)   // nach langer Pause nicht nachholen
            lastStep = t;
        hist[(size_t) histHead] = note;
        histHead = (histHead + 1) % trailLength;
        histCount = jmin (histCount + 1, trailLength);
    }
    stepFrac = (float) jlimit (0.0, 1.0, (t - lastStep) / stepSeconds);

    // Flügel: -20° <-> +16°, je Richtung 70 ms (singt) bzw. 450 ms (Ruhe)
    wingPhase = std::fmod (wingPhase + dt / (note >= 0 ? 0.07f : 0.45f), 2.0f);

    // Neigung: nach ~0.3 s ohne Wechsel zurück auf 0, weich nachgeführt
    const float wanted = (note >= 0 && t - tiltSince < 0.3) ? tiltTarget : 0.0f;
    tilt += (wanted - tilt) * jmin (1.0f, dt / 0.08f);

    // Notenschild ein-/ausblenden
    tagAlpha += ((note >= 0 ? 1.0f : 0.0f) - tagAlpha) * jmin (1.0f, dt / 0.06f);

    repaint();
}

void FlightScene::paint (Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float w = area.getWidth(), h = area.getHeight();
    if (w < 10.0f || h < 10.0f)
        return;

    Path clip;
    clip.addRoundedRectangle (area, 12.0f);
    g.saveState();
    g.reduceClipRegion (clip);

    // Hintergrund
    {
        // hell: Morgenhimmel; dunkel: Abendhimmel (tiefes Blau)
        ColourGradient bg (theme::pick (Colour (0xfff5fbf9), Colour (0xff1c2533)), 0.0f, 0.0f,
                           theme::pick (Colour (0xffecf1f8), Colour (0xff161b24)), 0.0f, h, false);
        bg.addColour (0.7, theme::pick (Colour (0xffeef4fb), Colour (0xff181e29)));
        g.setGradientFill (bg);
        g.fillRect (area);
    }

    // Bahnen je Halbton: Tonart zart blau, Oberkante als Hilfslinie (C kräftiger); wandern mit dem Tonbereich
    const int lo = (int) std::floor (window.low()) - 1, hi = (int) std::ceil (window.high()) + 2;
    const float kb = LiveKeyboard::width;   // Klaviatur links
    for (int n = lo; n <= hi; ++n)
    {
        const float y = laneY ((float) n);
        if (hb::scales::contains (n, root, scale))
        {
            g.setColour (Colour (30, 136, 229).withAlpha (theme::isDark() ? 0.14f : 0.06f));
            g.fillRect (kb, y - 5.0f, w - kb, 10.0f);
        }
        g.setColour (theme::pick (Colour (91, 96, 104), Colour (200, 208, 220)).withAlpha (n % 12 == 0 ? 0.28f : 0.08f));
        g.fillRect (kb, y - 5.0f, w - kb, 1.0f);
    }

    // Klaviatur links (wandert mit dem Folgen-Bereich); die gesungene Taste leuchtet
    {
        std::vector<LiveKeyboard::Lit> lit;
        if (note >= 0)
            lit.push_back ({ note, colour::melodyNote });
        LiveKeyboard::paint (g, h, [this] (float n) { return laneY (n); }, window.low(), window.high(), root, scale, lit);
    }

    drawFlower (g, { w - 150.0f, h - 120.0f, 150.0f, 120.0f });

    const float bx = birdX / designWidth * w;

    // Spur: je gesungene Note ein Balken auf ihrer Tonhöhe (runde Enden, klarer Anfang und Ende), wandert nach links,
    // Blau -> Violett, blendet aus. Ein Schritt = 95 ms = 7 px.
    {
        const auto xFor = [&] (float age) { return bx + 26.0f - age * 7.0f; };
        int age = 0;
        while (age < histCount)
        {
            const int n = histAt (age);
            if (n < 0) { ++age; continue; }
            int end = age;
            while (end + 1 < histCount && histAt (end + 1) == n)
                ++end;
            const float right = xFor ((float) age + stepFrac) + 8.0f - 1.5f;   // Ende der Note (neueste Seite)
            float left = xFor ((float) end + stepFrac) + 1.5f;                // Anfang der Note
            const float k = jlimit (0.0f, 1.0f, (0.5f * (float) (age + end) + stepFrac) / (float) trailLength);
            left = jmax (left, kb + 6.0f);
            if (right - left >= 4.0f)
            {
                const auto c = Colour::fromRGB ((uint8) roundToInt (30.0f + (142.0f - 30.0f) * k),
                                                (uint8) roundToInt (136.0f + (79.0f - 136.0f) * k),
                                                (uint8) roundToInt (229.0f + (224.0f - 229.0f) * k));
                const Rectangle<float> bar (left, laneY ((float) n) - 4.0f, right - left, 8.0f);
                ColourGradient fade (c.withAlpha (0.0f), kb + 6.0f, 0.0f, c.withAlpha (1.0f - k * 0.7f), kb + 60.0f, 0.0f, false);
                g.setGradientFill (fade);   // links vor der Klaviatur ausblenden
                g.fillRoundedRectangle (bar, 4.0f);
            }
            age = end + 1;
        }
    }

    // Kolibri (Box 120 x 90, Oberkante Y - 48), "bob" ±3 px in 1.6 s
    const float y = yNow * h;
    const float bob = -3.0f * std::cos ((float) (now / 1.6) * MathConstants<float>::pi);
    const float p = wingPhase < 1.0f ? wingPhase : 2.0f - wingPhase;
    const float wing = -20.0f + 36.0f * cubicBezier (0.42f, 0.0f, 0.58f, 1.0f, p);
    drawHummingbird (g, { bx, y - 48.0f + bob, 120.0f, 90.0f }, wing, tilt);

    // Notenschild rechts am Kolibri
    if (tagAlpha > 0.01f && shownNote >= 0)
    {
        const auto f = font (12.0f, Weight::bold);
        const auto text = noteName (shownNote);
        const float tw = GlyphArrangement::getStringWidth (f, text);
        const Rectangle<float> tag (bx + 112.0f, y - 12.0f, tw + 16.0f, 20.0f);
        // Schild: hell = dunkle Tinte mit weißer Schrift, dunkel = helle Pille mit dunkler Schrift
        g.setColour (theme::pick (Colour (0xff16181b), Colour (0xffe6e8eb)).withMultipliedAlpha (tagAlpha));
        g.fillRoundedRectangle (tag, 10.0f);
        g.setColour (theme::pick (Colours::white, Colour (0xff16181b)).withAlpha (tagAlpha));
        g.setFont (f);
        g.drawText (text, tag, Justification::centred, false);
    }

    g.restoreState();
}
}
