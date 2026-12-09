#include "SwarmScene.h"
#include "Critter.h"
#include "LiveKeyboard.h"

using namespace juce;

namespace cb
{
namespace
{
    constexpr float designWidth = 656.0f;   // Szenenbreite im Entwurf (Fenster 1060 x 720)
    const Colour seventhBody { 0xff33c8a8 };
    const Colour bassBody    { 0xffc8873a };
    const Colour laneColour  { 138, 122, 78 };
    const Colour tagColour   { Colour (22, 24, 27).withAlpha (0.82f) };


    /** CSS cubic-bezier(x1,y1,x2,y2) an der Stelle t (0..1); y darf überschwingen. */
    float cubicBezier (float x1, float y1, float x2, float y2, float t)
    {
        if (t <= 0.0f) return 0.0f;
        if (t >= 1.0f) return 1.0f;
        const auto bz = [] (float a, float b, float u) { return 3.0f * a * u * (1 - u) * (1 - u) + 3.0f * b * u * u * (1 - u) + u * u * u; };
        float l = 0.0f, r = 1.0f, u = t;
        for (int i = 0; i < 24; ++i)
        {
            u = 0.5f * (l + r);
            if (bz (x1, x2, u) < t) l = u; else r = u;
        }
        return bz (y1, y2, u);
    }

    float easeInOut (float p) { return cubicBezier (0.42f, 0.0f, 0.58f, 1.0f, p); }

    /** "alternate": 0 -> 1 -> 0 über zwei Perioden. */
    float alternate (double t, double period)
    {
        const float p = (float) std::fmod (t / period, 2.0);
        return p < 1.0f ? p : 2.0f - p;
    }

    struct Dance { Point<float> offset; float rotation = 0.0f; };

    // Werte aus den @keyframes in Bee.dc.html
    Dance orbit (double t)    // 1.4 s linear: rotate(a) translateX(9px) rotate(-a)
    {
        const float a = (float) std::fmod (t / 1.4, 1.0) * MathConstants<float>::twoPi;
        return { { 9.0f * std::cos (a), 9.0f * std::sin (a) }, 0.0f };
    }

    Dance sway (double t, double period)   // translate(-7,3) rotate(-7) <-> translate(7,-3) rotate(7), ease-in-out alternate
    {
        const float e = easeInOut (alternate (t, period));
        return { { -7.0f + 14.0f * e, 3.0f - 6.0f * e }, -7.0f + 14.0f * e };
    }

    Dance jit (double t)     // 0.22 s linear: 0,0 / 3,-2 / -2,2 / 2,3 / 0,0
    {
        static const Point<float> k[] = { { 0, 0 }, { 3, -2 }, { -2, 2 }, { 2, 3 }, { 0, 0 } };
        const float p = (float) std::fmod (t / 0.22, 1.0) * 4.0f;
        const int i = jlimit (0, 3, (int) p);
        const float f = p - (float) i;
        return { k[i] + (k[i + 1] - k[i]) * f, 0.0f };
    }

    Dance rest (double t)    // 1.2 s ease-in-out alternate: translateY(-1) <-> translateY(1)
    {
        return { { 0.0f, -1.0f + 2.0f * easeInOut (alternate (t, 1.2)) }, 0.0f };
    }

    void drawBeeAt (Graphics& g, Point<float> topLeft, const Dance& d, Colour body, float wingScale, float alpha)
    {
        const Rectangle<float> box (topLeft.x + d.offset.x, topLeft.y + d.offset.y, 64.0f, 52.0f);
        Graphics::ScopedSaveState s (g);
        if (d.rotation != 0.0f)
            g.addTransform (AffineTransform::rotation (degreesToRadians (d.rotation), box.getCentreX(), box.getCentreY()));
        if (alpha < 0.99f)
            g.beginTransparencyLayer (alpha);
        drawBee (g, box, body, wingScale);
        if (alpha < 0.99f)
            g.endTransparencyLayer();
    }

    void drawTag (Graphics& g, Point<float> topLeft, const String& text, float alpha)
    {
        if (alpha <= 0.01f)
            return;
        const auto f = font (11.0f, Weight::bold);
        const Rectangle<float> r (topLeft.x, topLeft.y, GlyphArrangement::getStringWidth (f, text) + 14.0f, 17.0f);
        g.setColour (tagColour.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, 8.5f);
        g.setColour (Colours::white.withAlpha (alpha));
        g.setFont (f);
        g.drawText (text, r, Justification::centred, false);
    }

    /** Waben unten rechts (SVG 190 x 140, right -10, bottom -14, Deckkraft .55). */
    void drawHoneycomb (Graphics& g, Point<float> origin)
    {
        static const Path comb = []
        {
            Path p;
            for (auto [x, y] : { std::pair<float, float> { 40.0f, 70.0f }, { 80.0f, 70.0f }, { 60.0f, 105.0f }, { 100.0f, 105.0f }, { 120.0f, 70.0f }, { 140.0f, 105.0f } })
            {
                p.startNewSubPath (x, y);
                p.lineTo (x + 20.0f, y - 11.5f);
                p.lineTo (x + 40.0f, y);
                p.lineTo (x + 40.0f, y + 23.0f);
                p.lineTo (x + 20.0f, y + 34.5f);
                p.lineTo (x, y + 23.0f);
                p.closeSubPath();
            }
            return p;
        }();
        const auto t = AffineTransform::translation (origin);
        g.setColour (Colour (0xfff4d27a).withAlpha (0.55f));
        g.fillPath (comb, t);
        g.setColour (Colour (0xffe0a526).withAlpha (0.55f));
        g.strokePath (comb, PathStrokeType (2.0f, PathStrokeType::mitered), t);
    }

    /** Mini-Kolibri des Melodie-Chips (SVG 120 x 90, im Chip 18 x 13). */
    void drawChipBird (Graphics& g, Rectangle<float> box)
    {
        static const Path body = Drawable::parseSVGPath ("M52 30C66 25 84 33 93 50C84 59 65 57 53 44Z");
        static const Path wing = Drawable::parseSVGPath ("M60 34C65 10 86 1 106 3C95 13 83 28 70 41Z");
        const float s = jmin (box.getWidth() / 120.0f, box.getHeight() / 90.0f);
        const auto t = AffineTransform::scale (s).translated (box.getCentreX() - 60.0f * s, box.getCentreY() - 45.0f * s);
        g.setColour (Colour (0xff1e88e5));
        g.fillPath (body, t);
        Path head;
        head.addEllipse (48.0f - 9.5f, 34.0f - 9.5f, 19.0f, 19.0f);
        g.setColour (colour::live);
        g.fillPath (head, t);
        Path beak;
        beak.startNewSubPath (22.0f, 36.5f);
        beak.lineTo (40.0f, 34.0f);
        g.setColour (colour::ink);
        g.strokePath (beak, PathStrokeType (5.0f * s, PathStrokeType::curved, PathStrokeType::rounded), t);   // Strichstärke gilt nach der Transformation
        g.setColour (Colour (0xff8e4fe0));
        g.fillPath (wing, t);
    }
}

SwarmScene::SwarmScene()
{
    setOpaque (false);
    setInterceptsMouseClicks (false, false);
    for (auto& step : trail)
        step.fill (-1);
    retarget();
}

float SwarmScene::columnX() const
{
    // Anker der Spur: kurz links vor der ersten Biene (wie die Spur hinter dem Kolibri)
    return 330.0f / designWidth * (float) getWidth() + 10.0f;
}

/** Entwurf: Y(n) = 6.1 % + (hi-n)/(hi-lo) * 78.2 % (Anteil der Höhe), hi/lo = sichtbarer Tonbereich. */
float SwarmScene::yFraction (float n) const
{
    const float lo = window.low(), hi = window.high();
    return (6.1f + (hi - n) / (hi - lo) * 78.2f) / 100.0f;
}

float SwarmScene::laneY (int n) const
{
    return yFraction ((float) n) * (float) getHeight();
}

Point<float> SwarmScene::targetFor (int i, int count, int n) const
{
    // Wie der Kolibri: die Bienen fliegen als Gruppe rechts im Feld, jede auf der Höhe ihres Akkordtons; leicht
    // versetzt, damit nahe Töne nicht übereinander liegen. Links davon liegt ihre Spur.
    ignoreUnused (count);
    if (! active)
        return { (60.0f + 48.0f * (float) i) / designWidth, 0.85f };
    return { (330.0f + 72.0f * (float) i) / designWidth, jlimit (0.0f, 0.9f, yFraction ((float) n)) };
}

void SwarmScene::retarget()
{
    const int count = jlimit (0, 4, (int) chord.size());
    const bool fresh = bees.empty();

    while ((int) bees.size() > count)
        bees.pop_back();
    while ((int) bees.size() < count)
    {
        Bee b;
        b.alpha = fresh ? 1.0f : 0.0f;
        b.start = -10.0;
        bees.push_back (b);
        bees.back().pos = bees.back().from = bees.back().to = targetFor ((int) bees.size() - 1, count, chord[bees.size() - 1]);
    }

    for (int i = 0; i < count; ++i)
    {
        auto& b = bees[(size_t) i];
        b.note = chord[(size_t) i];
        const auto t = targetFor (i, count, b.note);
        if (t != b.to)
        {
            b.from = b.pos;
            b.to = t;
            b.start = now;
        }
    }
    repaint();
}

void SwarmScene::setChord (const std::vector<int>& tones, int q, int bassNote)
{
    // Reihenfolge des Aufrufers bleibt (Biene i = Ton i von links; Ton 4 = Septime in #33C8A8)
    const std::vector<int> t (tones.begin(), tones.begin() + jmin ((int) tones.size(), 4));
    if (t == chord && jlimit (0, 2, q) == quality && bassNote == bass)
        return;
    chord = t;
    quality = jlimit (0, 2, q);
    bass = bassNote;
    retarget();
}

void SwarmScene::setSungNote (int midiNote)
{
    midiNote = midiNote < 0 ? -1 : midiNote;
    if (midiNote != sung)
    {
        sung = midiNote;
        repaint();
    }
}

void SwarmScene::setActive (bool on)
{
    if (on == active)
        return;
    active = on;
    retarget();
}

void SwarmScene::tick (double t)
{
    if (lastTime < 0.0)
        lastTime = t;
    const float dt = (float) jlimit (0.0, 0.1, t - lastTime);
    lastTime = now = t;

    // Tonbereich folgt den klingenden Akkordtönen und dem Gesang
    {
        float low = -1.0f, high = -1.0f;
        const auto add = [&] (int n) { if (n < 0) return; low = low < 0.0f ? (float) n : jmin (low, (float) n); high = jmax (high, (float) n); };
        if (active && (sounding || sung >= 0))
        {
            for (int n : chord) add (n);
            add (sung);
        }
        window.update (low, high, t);
    }

    for (size_t i = 0; i < bees.size(); ++i)
        bees[i].to = targetFor ((int) i, (int) bees.size(), bees[i].note);   // Ziel wandert mit dem Tonbereich

    for (auto& b : bees)
    {
        // weich wie der Kolibri: ease-out, ohne Überschwingen (0,25 s)
        const float p = (float) ((t - b.start) / 0.25);
        const float e = cubicBezier (0.0f, 0.0f, 0.58f, 1.0f, p);
        b.pos = { b.from.x + (b.to.x - b.from.x) * e, b.from.y + (b.to.y - b.from.y) * e };
        b.alpha = jmin (1.0f, b.alpha + dt / 0.3f);
    }

    // Spur: alle 95 ms die klingenden Töne ablegen (Stille = leerer Schritt)
    if (lastTrailTime < 0.0)
        lastTrailTime = t;
    while (t - lastTrailTime >= trailStep)
    {
        lastTrailTime += trailStep;
        trailHead = (trailHead + 1) % trailLength;
        auto& step = trail[(size_t) trailHead];
        step.fill (-1);
        if (active && sounding)
            for (size_t i = 0; i < chord.size() && i < 4; ++i)
                step[i] = chord[i];
    }

    const auto approach = [dt] (float& v, float target) { v += (target - v) * jmin (1.0f, dt / 0.1f); };
    approach (labelAlpha, active ? 1.0f : 0.0f);
    approach (bassAlpha, active && bass >= 0 ? 1.0f : 0.0f);

    repaint();
}

void SwarmScene::paint (Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float w = area.getWidth(), h = area.getHeight();
    if (w < 10.0f || h < 10.0f)
        return;

    Path clip;
    clip.addRoundedRectangle (area, 12.0f);
    Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (clip);

    // Hintergrund
    {
        ColourGradient bg (theme::pick (Colour (0xfffffaee), Colour (0xff27231b)), 0.0f, 0.0f,
                           theme::pick (Colour (0xfff3f6ec), Colour (0xff1d1f1a)), 0.0f, h, false);
        bg.addColour (0.6, theme::pick (Colour (0xfffaf7ec), Colour (0xff222019)));
        g.setGradientFill (bg);
        g.fillRect (area);
    }

    // Bahnen je C und G im sichtbaren Bereich, gestrichelt (C kräftiger); wandern mit. Namen stehen auf der Klaviatur.
    const float kb = LiveKeyboard::width;
    for (int n = (int) std::floor (window.low()) - 2; n <= (int) std::ceil (window.high()) + 2; ++n)
    {
        if (n % 12 != 0 && n % 12 != 7)
            continue;
        const float y = std::round (laneY (n));
        if (y < 0.0f || y > h)
            continue;
        g.setColour (theme::pick (laneColour, Colour (214, 196, 140)).withAlpha (n % 12 == 0 ? 0.35f : 0.15f));
        for (float x = kb; x < w; x += 6.0f)
            g.fillRect (x, y, jmin (3.0f, w - x), 1.0f);
    }

    drawHoneycomb (g, { w + 10.0f - 190.0f, h + 14.0f - 140.0f });

    const auto topLeft = [&] (const Bee& b) { return Point<float> (b.pos.x * w, b.pos.y * h - 26.0f); };

    // Spur: je Akkordton ein Balken auf seiner Tonhöhe (runde Enden, klarer Anfang und Ende je Ton), wandert nach links
    // und blendet aus; Bee-Gelb (4. Ton = Septime in Türkis)
    {
        const float scroll = (float) jlimit (0.0, 1.0, (now - lastTrailTime) / trailStep) * 7.0f;   // weich statt springend
        const auto noteAt = [this] (int age, int i) { return trail[(size_t) ((trailHead - age + trailLength) % trailLength)][(size_t) i]; };
        for (int i = 0; i < 4; ++i)
        {
            // jede Biene zieht ihre eigene Spur: Anker kurz hinter der Biene dieses Tons
            const float anchor = i < (int) bees.size() ? bees[(size_t) i].pos.x * w + 10.0f : columnX();
            int age = 0;
            while (age < trailLength)
            {
                const int n = noteAt (age, i);
                if (n < 0) { ++age; continue; }
                int end = age;
                while (end + 1 < trailLength && noteAt (end + 1, i) == n)
                    ++end;
                const float right = anchor - (float) age * 7.0f - scroll + 8.0f - 1.5f;
                const float left = jmax (kb + 6.0f, anchor - (float) end * 7.0f - scroll + 1.5f);
                const float y = laneY (n);
                const float k = jlimit (0.0f, 1.0f, 0.5f * (float) (age + end) / (float) trailLength);
                if (right - left >= 4.0f && y > -4.0f && y < h + 4.0f)
                {
                    const auto c = (i == 3 ? seventhBody : colour::chordNote).interpolatedWith (Colour (0xffe0a526), k);
                    ColourGradient fade (c.withAlpha (0.0f), kb + 6.0f, 0.0f, c.withAlpha (1.0f - k * 0.75f), kb + 60.0f, 0.0f, false);
                    g.setGradientFill (fade);
                    g.fillRoundedRectangle (Rectangle<float> (left, y - 4.0f, right - left, 8.0f), 4.0f);
                }
                age = end + 1;
            }
        }
    }

    // Klaviatur links (wandert mit): Akkordtöne leuchten gelb, der gesungene Ton blau
    {
        std::vector<LiveKeyboard::Lit> lit;
        if (active)
        {
            for (size_t i = 0; i < chord.size() && i < 4; ++i)
                lit.push_back ({ chord[i], i == 3 ? seventhBody : colour::chordNote });
            if (sung >= 0)
                lit.push_back ({ sung, colour::melodyNote });
            if (bass >= 0 && bassAlpha > 0.5f)
                lit.push_back ({ bass, bassBody });   // Bass: eigene Farbe (Honigbraun), keine eigene Figur
        }
        LiveKeyboard::paint (g, h, [this] (float n) { return yFraction (n) * (float) getHeight(); }, window.low(), window.high(),
                             keyRoot, keyScale, lit);

        // Bass unterhalb des sichtbaren Bereichs: kleines Schild unten an der Klaviatur ("▾ A2"), nichts abgeschnitten
        if (bass >= 0 && bassAlpha > 0.01f && yFraction ((float) bass) * h > h - 6.0f)
        {
            const auto f = font (10.0f, Weight::bold);
            const auto text = String::fromUTF8 ("\xe2\x96\xbe ") + noteName (bass);
            const auto tag = Rectangle<float> (2.0f, h - 26.0f, LiveKeyboard::width - 6.0f, 18.0f);
            g.setColour (bassBody.withAlpha (bassAlpha));
            g.fillRoundedRectangle (tag, 9.0f);
            g.setColour (Colours::white.withAlpha (bassAlpha));
            g.setFont (f);
            g.drawText (text, tag, Justification::centred, false);
        }
    }

    // Gestrichelte Verbindungslinie (Qualitätsfarbe, 2 px, 3/5, Deckkraft .55)
    const auto& q = qualityStyle (quality);
    if (labelAlpha > 0.01f && bees.size() >= 2)
    {
        Path link;
        for (size_t i = 0; i < bees.size(); ++i)
        {
            const Point<float> p (bees[i].pos.x * w + 34.0f, bees[i].pos.y * h + 0.027f * h);
            if (i == 0) link.startNewSubPath (p); else link.lineTo (p);
        }
        Path dashed;
        const float dashes[] = { 3.0f, 5.0f };
        PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded).createDashedStroke (dashed, link, dashes, 2);
        g.setColour (q.c.withAlpha (0.55f * labelAlpha));
        g.fillPath (dashed);
    }

    const float wingScale = 1.0f - 0.6f * alternate (now, 0.06);

    // Bienen je Akkordton
    for (size_t i = 0; i < bees.size(); ++i)
    {
        const auto& b = bees[i];
        const double t = now + 0.37 * (double) i;   // animation-delay -(i * 0.37) s
        const Dance d = ! active ? rest (t) : (quality == 0 ? orbit (t) : (quality == 1 ? sway (t, 1.8) : jit (t)));
        const auto p = topLeft (b);
        drawBeeAt (g, p, d, i == 3 ? seventhBody : q.body, wingScale, b.alpha);
        drawTag (g, p + Point<float> (14.0f, 54.0f), noteName (b.note), labelAlpha * b.alpha);
    }

    // Chip unten links: Mini-Kolibri + gerade geltender gesungener Ton
    {
        const auto f = font (12.0f, Weight::bold);
        const auto text = active ? noteName (sung) : noteName (-1);
        const float tw = GlyphArrangement::getStringWidth (f, text);
        const Rectangle<float> chip (LiveKeyboard::width + 8.0f, h - 10.0f - 26.0f, 10.0f + 18.0f + 8.0f + tw + 10.0f, 26.0f);
        drawSoftShadow (g, chip, 13.0f, 1.0f, 3.0f, 0.15f);
        g.setColour (colour::card.withAlpha (0.85f));
        g.fillRoundedRectangle (chip, 13.0f);
        drawChipBird (g, { chip.getX() + 10.0f, chip.getCentreY() - 6.5f, 18.0f, 13.0f });
        g.setColour (colour::text);
        g.setFont (f);
        g.drawText (text, Rectangle<float> (chip.getX() + 36.0f, chip.getY(), tw + 2.0f, chip.getHeight()), Justification::centredLeft, false);
    }
}
}
