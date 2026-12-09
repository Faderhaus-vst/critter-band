#include "PondScene.h"

using namespace juce;

namespace cb
{
namespace
{
    constexpr double tickSeconds = 0.06;   // Schlag-Tick (Entwurf ~52..60 ms)
    constexpr float pi = MathConstants<float>::pi;

    Path svg (const char* d)                { return Drawable::parseSVGPath (String (d)); }
    Colour rgb (uint32 argb)                { return Colour (argb); }

    Rectangle<float> ell (float cx, float cy, float rx, float ry)
    {
        return { cx - rx, cy - ry, rx * 2.0f, ry * 2.0f };
    }

    void addEll (Path& p, float cx, float cy, float rx, float ry)   { p.addEllipse (ell (cx, cy, rx, ry)); }
    void addCircle (Path& p, float cx, float cy, float r)            { addEll (p, cx, cy, r, r); }

    void fill (Graphics& g, const Path& p, Colour c, const AffineTransform& t = {})
    {
        g.setColour (c);
        g.fillPath (p, t);
    }

    void stroke (Graphics& g, const Path& p, Colour c, float width, const AffineTransform& t = {})
    {
        g.setColour (c);
        g.strokePath (p, PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded), t);
    }

    void fillEll (Graphics& g, float cx, float cy, float rx, float ry, Colour c)
    {
        g.setColour (c);
        g.fillEllipse (ell (cx, cy, rx, ry));
    }

    //==========================================================================
    /** Seerosenblatt wie leaf() im Entwurf: Ellipse mit Kerbe in Richtung n (Spaltbreite g, Kerbe bis 42 %). */
    Path leafPath (float cx, float cy, float rx, float ry, float n, float gap)
    {
        Path p;
        const float st = n + gap, en = n + 2.0f * pi - gap;
        for (int k = 0; k <= 40; ++k)
        {
            const float q = st + (en - st) * (float) k / 40.0f;
            const Point<float> pt { cx + rx * std::cos (q), cy + ry * std::sin (q) };
            if (k == 0) p.startNewSubPath (pt);
            else        p.lineTo (pt);
        }
        p.lineTo (cx + rx * 0.42f * std::cos (n), cy + ry * 0.42f * std::sin (n));
        p.closeSubPath();
        return p;
    }

    Path veinsPath (float cx, float cy, float rx, float ry, float n)
    {
        Path p;
        for (int k = 1; k <= 7; ++k)
        {
            const float q = n + (float) k * 2.0f * pi / 8.0f;
            p.startNewSubPath (cx, cy);
            p.lineTo (cx + rx * 0.82f * std::cos (q), cy + ry * 0.82f * std::sin (q));
        }
        return p;
    }

    //==========================================================================
    // Frösche: Farben (D), Blätter (LV) und Posen (P) aus Frog.dc.html

    struct FrogLook
    {
        const char* name;
        Colour skin, dark;
        float leafRx, leafRy, notch;
        Colour edge, leafDark, leafLight;
    };

    const FrogLook& frogLook (int i)
    {
        static const FrogLook looks[3] = {
            { "Kick",   rgb (0xff3dbe6b), rgb (0xff2e9e55), 88.0f, 17.0f, pi * 0.5f - 0.55f,
              rgb (0xff3f9659), rgb (0xff4fa868), rgb (0xff6cc486) },
            { "Snare",  rgb (0xff2fb59a), rgb (0xff23907a), 92.0f, 18.0f, pi * 0.5f + 0.6f,
              rgb (0xff2f8a5e), rgb (0xff3e9e6c), rgb (0xff5dbb86) },
            { "Hi-Hat", rgb (0xff7cc24a), rgb (0xff5e9f33), 84.0f, 16.0f, pi * 0.5f + 0.3f,
              rgb (0xff5a9a3a), rgb (0xff6faf4b), rgb (0xff8cc968) },
        };
        return looks[jlimit (0, 2, i)];
    }

    struct Hand { Point<float> hand; bool hasStick; Point<float> tip; };
    struct Pose { Hand left, right; };

    Pose pose (int instrument, bool hot)
    {
        switch (instrument)
        {
            case 0:  return hot ? Pose { { { 80, 131 }, false, {} },          { { 136, 144 }, true, { 114, 158 } } }
                                : Pose { { { 80, 131 }, false, {} },          { { 150, 110 }, true, { 156, 86 } } };
            case 1:  return hot ? Pose { { { 64, 144 }, true, { 88, 148 } },  { { 136, 144 }, true, { 112, 148 } } }
                                : Pose { { { 56, 134 }, true, { 76, 116 } },  { { 144, 134 }, true, { 124, 116 } } };
            default: return hot ? Pose { { { 62, 164 }, false, {} },          { { 146, 112 }, true, { 176, 116 } } }
                                : Pose { { { 62, 164 }, false, {} },          { { 150, 102 }, true, { 166, 80 } } };
        }
    }

    Path armPath (Point<float> shoulder, Point<float> hand, float side)
    {
        const float ex = (shoulder.x + hand.x) * 0.5f + side * 10.0f;
        const float ey = (shoulder.y + hand.y) * 0.5f + 6.0f;
        Path p;
        p.startNewSubPath (shoulder);
        p.quadraticTo (ex, ey, hand.x, hand.y);
        return p;
    }

    //==========================================================================
    /** Alle festen Pfade, einmal geparst. Koordinaten wie die SVGs im Entwurf. */
    struct Art
    {
        // Himmel (Wolke 120 x 40, Vögel 40 x 16)
        Path cloud, birds;
        // Baumreihe (1100 x 120, mittig)
        Path treesFar, firs, bushes, trunks, trunk2;
        // Hügel (700 x 70, auf Breite gestreckt)
        Path hill1, hill2;
        // Ufer (1100 x 24, mittig)
        Path grass, pebbles, pebblesDark;
        // Glanzlinien (760 x 20)
        Path wave1, wave2;
        // Rohrkolben (70 x 150)
        Path stemsL, headsL, leavesL, stemsR, headsR, leavesR;
        // kleine Seerosen
        Path lilyR, lilyRNotch, lilyRFlower, lilyL, lilyLNotch;

        // Frosch (200 x 214)
        Path feet, thighL, thighR, toes, body, eyeBumps, eyeWhites, pupils, eyesShut, cheeks, mouthRest, mouthHot;
        Path budA, budB, budC;
        Path kickFeet, kickLugs, snareStand, snareShell, snareHoopLow, snareHoopTop, snareLugs, hatStand;
        std::array<Path, 3> leafEdge, leafTop, leafIn, veins;
        Path babyLeaf;

        Art()
        {
            addCircle (cloud, 34, 24, 12);
            addCircle (cloud, 56, 17, 15);
            addCircle (cloud, 80, 22, 12);
            addCircle (cloud, 96, 28, 8);
            cloud.addRoundedRectangle (22.0f, 24.0f, 82.0f, 12.0f, 6.0f);
            birds = svg ("M2 8q5-6 9 0q4-6 9 0M24 12q4-5 7 0q3-5 7 0");

            const float farTrees[][3] = { { 40, 92, 26 }, { 74, 84, 30 }, { 108, 96, 22 }, { 300, 94, 24 }, { 330, 86, 28 },
                                     { 520, 96, 20 }, { 548, 88, 26 }, { 580, 98, 18 }, { 780, 90, 26 }, { 812, 96, 20 },
                                     { 1000, 88, 28 }, { 1036, 96, 22 } };
            for (auto& c : farTrees)
                addCircle (treesFar, c[0], c[1], c[2]);
            firs = svg ("M190 120L208 54L226 120ZM214 120L234 40L254 120ZM420 120L436 66L452 120Z"
                        "M680 120L698 50L716 120ZM706 120L722 70L738 120ZM900 120L918 58L936 120Z");
            const float bush[][3] = { { 140, 104, 18 }, { 160, 98, 20 }, { 620, 104, 16 }, { 640, 98, 20 }, { 960, 104, 18 } };
            for (auto& c : bush)
                addCircle (bushes, c[0], c[1], c[2]);
            trunks = svg ("M372 120V86M372 100l-8-8M372 96l7-7");
            trunk2 = svg ("M404 120V100");

            hill1 = svg ("M0 46Q50 20 110 34T230 30T350 22T470 32T590 20T700 30V70H0Z");
            hill2 = svg ("M0 54Q70 36 150 48T310 44T470 50T620 42T700 48V70H0Z");

            grass = svg ("M60 22q4-14 6 0q3-12 6 0q4-10 6 0ZM250 22q4-12 6 0q3-14 6 0ZM470 22q4-12 6 0q3-10 6 0q4-14 6 0Z"
                         "M760 22q4-14 6 0q3-12 6 0ZM980 22q3-12 6 0q4-14 6 0Z");
            addEll (pebbles, 120, 20, 12, 5);
            addEll (pebbles, 600, 20, 10, 4.5f);
            addEll (pebbles, 880, 20, 13, 5);
            addEll (pebblesDark, 134, 21, 7, 3.5f);
            addEll (pebblesDark, 866, 21, 6, 3);

            wave1 = svg ("M20 10h60M150 8h90M330 11h50M470 9h80M640 10h60");
            wave2 = svg ("M80 10h70M260 9h40M400 11h90M590 9h60");

            stemsL = svg ("M18 150V40M32 150V22M48 150V54M58 150V70");
            headsL.addRoundedRectangle (13.0f, 30.0f, 10.0f, 28.0f, 5.0f);
            headsL.addRoundedRectangle (27.0f, 12.0f, 10.0f, 30.0f, 5.0f);
            leavesL = svg ("M40 150Q30 100 8 80M44 150Q56 110 68 96");
            stemsR = svg ("M18 150V46M32 150V28M48 150V60");
            headsR.addRoundedRectangle (27.0f, 18.0f, 10.0f, 28.0f, 5.0f);
            leavesR = svg ("M40 150Q30 100 8 84M44 150Q56 112 68 98");

            addEll (lilyR, 40, 18, 34, 9);
            lilyRNotch = svg ("M40 18L72 12L74 18Z");
            lilyRFlower = svg ("M34 14q4-10 8 0q4-10 8 0q-8 6-16 0Z");
            addEll (lilyL, 30, 14, 26, 7);
            lilyLNotch = svg ("M30 14L56 9L57 14Z");

            // Frosch
            feet = svg ("M70 180c-18 0-30 8-30 14h34c4-4 2-12-4-14ZM130 180c18 0 30 8 30 14h-34c-4-4-2-12 4-14Z");
            addEll (thighL, 66, 172, 22, 15);
            thighL.applyTransform (AffineTransform::rotation (-24.0f * pi / 180.0f, 66.0f, 172.0f));
            addEll (thighR, 134, 172, 22, 15);
            thighR.applyTransform (AffineTransform::rotation (24.0f * pi / 180.0f, 134.0f, 172.0f));
            const float toe[][2] = { { 41, 194 }, { 50, 196 }, { 60, 196.5f }, { 159, 194 }, { 150, 196 }, { 140, 196.5f } };
            for (auto& t : toe)
                addCircle (toes, t[0], t[1], 3.4f);
            addEll (body, 100, 152, 40, 38);
            addEll (body, 100, 102, 47, 31);   // Kopf
            addCircle (eyeBumps, 76, 76, 16);
            addCircle (eyeBumps, 124, 76, 16);
            addCircle (eyeWhites, 76, 76, 11);
            addCircle (eyeWhites, 124, 76, 11);
            addCircle (pupils, 76, 77, 5.5f);
            addCircle (pupils, 124, 77, 5.5f);
            eyesShut = svg ("M68 79q8-8 16 0M116 79q8-8 16 0");
            addCircle (cheeks, 70, 110, 5);
            addCircle (cheeks, 130, 110, 5);
            mouthRest = svg ("M88 114q12 8 24 0");
            mouthHot = svg ("M88 112q12 14 24 0q-12 3-24 0Z");

            budA = svg ("M24 184c-7-9-2-18 5-20 4 6 3 15-5 20Z");
            budB = svg ("M24 184c1-10 9-15 16-14-2 8-8 13-16 14Z");
            budC = svg ("M24 184c-7-5-15-4-19 0 6 4 13 4 19 0Z");

            kickFeet = svg ("M78 184l-6 9M122 184l6 9");
            const float lug[][2] = { { 100, 129 }, { 71, 158 }, { 129, 158 }, { 100, 187 } };
            for (auto& l : lug)
                addCircle (kickLugs, l[0], l[1], 2.6f);

            snareStand = svg ("M100 172v14M100 184l-18 9M100 184l18 9");
            snareShell = svg ("M60 146V162A40 9 0 0 0 140 162V146Z");
            snareHoopLow = svg ("M60 159A40 9 0 0 0 140 159V162A40 9 0 0 1 60 162Z");
            snareHoopTop = svg ("M60 146A40 9 0 0 0 140 146V149.5A40 9 0 0 1 60 149.5Z");
            const float lugX[] = { 67.5f, 82.5f, 97.5f, 112.5f, 127.5f };
            const float lugY[] = { 156.5f, 158.8f, 159.5f, 158.8f, 156.5f };
            for (int i = 0; i < 5; ++i)
                snareLugs.addRoundedRectangle (lugX[i], lugY[i], 5.0f, 7.0f, 2.5f);

            hatStand = svg ("M166 116v74M166 186l-11 8M166 186l11 8");

            for (int i = 0; i < 3; ++i)
            {
                const auto& f = frogLook (i);
                leafEdge[(size_t) i] = leafPath (100, 192, f.leafRx, f.leafRy, f.notch, 0.16f);
                leafTop[(size_t) i]  = leafPath (100, 188, f.leafRx, f.leafRy, f.notch, 0.16f);
                leafIn[(size_t) i]   = leafPath (98, 187, f.leafRx * 0.84f, f.leafRy * 0.76f, f.notch, 0.2f);
                veins[(size_t) i]    = veinsPath (100, 188, f.leafRx, f.leafRy, f.notch);
            }
            babyLeaf = leafPath (187, 205, 18, 4.5f, pi - 0.2f, 0.3f);
        }
    };

    const Art& art()
    {
        static const Art a;
        return a;
    }

    /** Lage der drei Frösche: Mitte x (Anteil der Breite, Entwurf 122/344/566 von 656 px) und Maßstab. */
    constexpr float frogCentre[3] = { 122.0f / 656.0f, 344.0f / 656.0f, 566.0f / 656.0f };
    constexpr float labelHeight = 16.0f, labelGap = 2.0f, bottomGap = 6.0f;

    float frogScale (float w, float h)
    {
        return jlimit (0.7f, 1.1f, jmin (h / 393.0f, w / 656.0f));
    }

    float wobble (double t, double period, float amp)
    {
        // ease-in-out hin und her (CSS alternate): Sinus
        return -amp * (float) std::cos (MathConstants<double>::twoPi * t / (2.0 * period));
    }
}

//==============================================================================
PondScene::PondScene()
{
    setOpaque (false);
    setInterceptsMouseClicks (false, false);
    ignoreUnused (art());   // Pfade schon beim Aufbau parsen, nicht im ersten paint
}

void PondScene::hit (int instrument, float velocity)
{
    if (! active || instrument < 0 || instrument > 2)
        return;
    auto& h = hits[(size_t) instrument];
    // Neuer Schlag, auch mitten im laufenden: Dauer nach dem Abstand zum vorigen Treffer, damit der Arm bis zum
    // nächsten Treffer wieder ausholt (schnelle 16tel = kurze, schnelle Bewegung)
    const double gap = now - h.time;
    h.interval = gap;
    h.duration = jlimit (0.05, 0.24, gap * 0.85);
    h.time = now;
    h.velocity = jlimit (0.0f, 1.0f, velocity);
    ++h.count;
}

float PondScene::strikeAmount (int instrument) const noexcept
{
    const auto& h = hits[(size_t) jlimit (0, 2, instrument)];
    if (! active)
        return 0.0f;
    const double p = (now - h.time) / h.duration;
    if (p < 0.0 || p >= 1.0)
        return 0.0f;
    // sofort auf dem Instrument, dann zurück ausholen (ease-in-out)
    const float k = (float) p;
    return 1.0f - k * k * (3.0f - 2.0f * k);
}

bool PondScene::eyesClosed (int instrument) const noexcept
{
    const auto& h = hits[(size_t) jlimit (0, 2, instrument)];
    if (! active)
        return false;
    const double since = now - h.time;
    const bool fastRun = h.interval < 0.25;   // schnelle Folge: konzentriert spielen
    return since >= 0.0 && (since < 0.24 || (fastRun && since < h.interval * 1.6 + 0.08));
}

void PondScene::tick (double timeSeconds)
{
    now = timeSeconds;
    repaint();
}

void PondScene::setActive (bool on)
{
    if (active == on)
        return;
    active = on;
    if (! active)
        for (auto& h : hits)
            h = {};
    repaint();
}

double PondScene::ageTicks (int instrument) const
{
    return (now - hits[(size_t) instrument].time) / tickSeconds;
}

//==============================================================================
void PondScene::paintBackground (Graphics& g, float w, float h) const
{
    const auto& a = art();
    const float shore = h * 0.3f;   // Hügel-Oberkante, alles Ufer-Nahe relativ dazu
    const float midX = w * 0.5f - 550.0f;

    // Himmel
    g.setGradientFill (ColourGradient (rgb (0xfff4faf6), 0, 0, rgb (0xffe6f3ec), 0, h, false));
    g.fillRect (0.0f, 0.0f, w, h);

    // Sonne angeschnitten oben rechts
    fillEll (g, w - 23.0f, 23.0f, 40.0f, 40.0f, rgb (0xfffff3c9).withAlpha (0.55f));
    fillEll (g, w - 23.0f, 23.0f, 24.0f, 24.0f, rgb (0xffffe59a).withAlpha (0.9f));

    // Wolken treiben (±14 px, 20 s bzw. 26 s)
    fill (g, a.cloud, Colours::white, AffineTransform::translation (w * 0.10f + wobble (now, 20.0, 14.0f), h * 0.07f));
    fill (g, a.cloud, Colours::white.withAlpha (0.85f),
          AffineTransform::scale (0.75f).translated (w * 0.48f + wobble (now + 7.0, 26.0, 14.0f), h * 0.14f));

    // Vögel
    stroke (g, a.birds, rgb (0xff7d8a84), 1.6f, AffineTransform::translation (w * 0.32f, h * 0.09f));

    // Baumreihe
    {
        const auto t = AffineTransform::translation (midX, shore - 72.0f);
        fill (g, a.treesFar, rgb (0xffcfe6d6), t);
        fill (g, a.firs, rgb (0xffb5d8c0), t);
        fill (g, a.bushes, rgb (0xffa6cfb3), t);
        stroke (g, a.trunks, rgb (0xffa8957a), 4.0f, t);
        g.saveState();
        g.addTransform (t);
        fillEll (g, 358, 80, 16, 16, rgb (0xffafd5ba));
        fillEll (g, 386, 80, 16, 16, rgb (0xffafd5ba));
        fillEll (g, 372, 66, 19, 19, rgb (0xffbcddc5));
        fillEll (g, 372, 84, 14, 14, rgb (0xffafd5ba));
        g.restoreState();
        stroke (g, a.trunk2, rgb (0xffa8957a), 3.0f, t);
        g.saveState();
        g.addTransform (t);
        fillEll (g, 404, 94, 11, 11, rgb (0xffb9dbc3));
        g.restoreState();
    }

    // zwei Hügel-Ebenen (auf ganze Breite gestreckt)
    {
        const auto t = AffineTransform::scale (w / 700.0f, 1.0f).translated (0.0f, shore);
        fill (g, a.hill1, rgb (0xffd5ebdc), t);
        fill (g, a.hill2, rgb (0xffc3e2cd), t);
    }

    // Wasser
    {
        const float top = shore + 62.0f;
        ColourGradient water (rgb (0xffd3ecea), 0, top, rgb (0xffa3d3d6), 0, h, false);
        water.addColour (0.6, rgb (0xffb2dcdd));
        g.setGradientFill (water);
        g.fillRect (0.0f, top, w, jmax (0.0f, h - top));
    }

    // Ufer: Grasbüschel und Kiesel
    {
        const auto t = AffineTransform::translation (midX, shore + 50.0f);
        fill (g, a.grass, rgb (0xff9fcdae), t);
        fill (g, a.pebbles, rgb (0xffb9c3bd), t);
        fill (g, a.pebblesDark, rgb (0xffa7b2ab), t);
    }

    // Glanzlinien (±12 px, 4 s bzw. 5 s)
    stroke (g, a.wave1, Colours::white.withAlpha (0.7f), 2.0f,
            AffineTransform::translation (-30.0f + wobble (now, 4.0, 12.0f), shore + 84.0f));
    stroke (g, a.wave2, Colours::white.withAlpha (0.55f), 2.0f,
            AffineTransform::translation (-10.0f + wobble (now + 1.3, 5.0, 12.0f), h * 0.78f - 20.0f));

    // Rohrkolben links und rechts (rechts gespiegelt)
    {
        const auto tl = AffineTransform::translation (6.0f, shore);
        stroke (g, a.stemsL, rgb (0xff5e9e6e), 3.0f, tl);
        fill (g, a.headsL, rgb (0xff8a6a3e), tl);
        stroke (g, a.leavesL, rgb (0xff76b886), 3.0f, tl);

        const auto tr = AffineTransform::scale (-1.0f, 1.0f).translated (w - 6.0f, shore);
        stroke (g, a.stemsR, rgb (0xff5e9e6e), 3.0f, tr);
        fill (g, a.headsR, rgb (0xff8a6a3e), tr);
        stroke (g, a.leavesR, rgb (0xff76b886), 3.0f, tr);
    }

    // kleine Seerosenblätter
    {
        const auto tr = AffineTransform::translation (w - 110.0f, h * 0.88f - 30.0f);
        fill (g, a.lilyR, rgb (0xff5db676), tr);
        fill (g, a.lilyRNotch, rgb (0xffb2dcdd), tr);
        fill (g, a.lilyRFlower, rgb (0xfff59ab5), tr);
        const auto tl = AffineTransform::translation (40.0f, h * 0.92f - 24.0f);
        fill (g, a.lilyL, rgb (0xff5db676), tl);
        fill (g, a.lilyLNotch, rgb (0xffa9d7da), tl);
    }
}

//==============================================================================
void PondScene::paintFrog (Graphics& g, int idx, AffineTransform t) const
{
    const auto& a = art();
    const auto& f = frogLook (idx);
    const auto& hitInfo = hits[(size_t) idx];
    const double age = active ? ageTicks (idx) : 1.0e9;
    const float strike = strikeAmount (idx);
    const bool hot = strike > 0.45f;          // Fell/Becken blitzt, solange der Arm unten ist
    const bool closed = eyesClosed (idx);     // Augen zu und Maul offen beim Spielen
    const float vel = 0.5f + 0.5f * hitInfo.velocity;
    const auto i = (size_t) idx;

    g.saveState();
    g.addTransform (t);

    // Wasser-Ring (wächst ~12 Ticks, blendet aus)
    if (age >= 0.0 && age < 12.0)
    {
        const float r = (float) age;
        const float alpha = (0.9f - r / 14.0f) * (0.55f + 0.45f * hitInfo.velocity);
        g.setColour (Colours::white.withAlpha (jlimit (0.0f, 1.0f, alpha)));
        g.drawEllipse (ell (100.0f, 192.0f, f.leafRx + r * 5.0f, f.leafRy + r * 1.2f), 2.0f);
    }

    // Baby-Blatt im Wasser (Hi-Hat)
    if (idx == 2)
    {
        fillEll (g, 188, 207, 20, 6, rgb (0xff4c8f3a));
        fill (g, a.babyLeaf, rgb (0xff86c25f));
    }

    // Seerosenblatt, vibriert nach dem Schlag (seitlich wackeln, stauchen, ausklingen)
    {
        AffineTransform pad;
        if (age >= 0.0 && age < 6.0)
        {
            const float k = 1.0f - (float) age / 6.0f;
            const float w = -std::cos (pi * (float) age) * k * vel;   // Entwurf: (a % 2 ? 1 : -1) * k, hier gleitend
            pad = AffineTransform::scale (1.0f + w * 0.03f, 1.0f - k * vel * 0.08f, 100.0f, 188.0f)
                      .translated (w * 2.5f, k * vel * 1.5f);
        }
        fill (g, a.leafEdge[i], f.edge, pad);
        fill (g, a.leafTop[i], f.leafDark, pad);
        fill (g, a.leafIn[i], f.leafLight, pad);
        stroke (g, a.veins[i], f.leafDark, 1.4f, pad);

        g.saveState();
        g.addTransform (pad);
        if (idx == 0)   // Blüte
        {
            fill (g, a.budA, rgb (0xfff57aa4));
            fill (g, a.budB, rgb (0xfff0427e));
            fill (g, a.budC, rgb (0xfff8a3bf));
            fillEll (g, 24, 182, 2.2f, 2.2f, rgb (0xffffd25a));
        }
        else if (idx == 1)   // Tropfen
        {
            for (auto d : { Rectangle<float> (ell (132, 200, 4.5f, 2.6f)), ell (72, 201, 3.2f, 1.9f) })
            {
                g.setColour (rgb (0xffe4f6fa));
                g.fillEllipse (d);
                g.setColour (rgb (0xff9fd3dc));
                g.drawEllipse (d, 1.0f);
            }
            fillEll (g, 130.8f, 199.2f, 1, 1, Colours::white);
        }
        fillEll (g, 100, 190, 46, 6, rgb (0xff123d24).withAlpha (0.14f));
        g.restoreState();
    }

    // Hi-Hat-Ständer (hinter dem Frosch)
    if (idx == 2)
    {
        stroke (g, a.hatStand, rgb (0xff8a929c), 3.0f);
        fillEll (g, 166, 194.5f, 14, 2.5f, rgb (0xff123d24).withAlpha (0.18f));
    }

    // Beine, Körper, Kopf
    fill (g, a.feet, f.dark);
    fill (g, a.thighL, f.dark);
    fill (g, a.thighR, f.dark);
    fill (g, a.toes, f.dark);
    fill (g, a.body, f.skin);
    fillEll (g, 100, 162, 26, 24, rgb (0xffe9f4cf));
    fill (g, a.eyeBumps, f.skin);

    if (closed)
    {
        stroke (g, a.eyesShut, colour::ink, 3.0f);
    }
    else
    {
        fill (g, a.eyeWhites, Colours::white);
        fill (g, a.pupils, colour::ink);
    }
    fill (g, a.cheeks, rgb (0xfff28ca0).withAlpha (0.55f));

    if (closed)
    {
        fill (g, a.mouthHot, rgb (0xffb8334f));
        g.setColour (colour::ink);
        g.strokePath (a.mouthHot, PathStrokeType (2.4f, PathStrokeType::curved, PathStrokeType::rounded));
    }
    else
    {
        stroke (g, a.mouthRest, colour::ink, 2.4f);
    }

    const Colour head = hot ? Colours::white : rgb (0xfff2efe6);   // Fell blitzt

    if (idx == 0)   // Kick auf zwei Füßchen
    {
        stroke (g, a.kickFeet, rgb (0xff8a929c), 3.0f);
        fillEll (g, 100, 192, 30, 4, rgb (0xff123d24).withAlpha (0.2f));
        fillEll (g, 100, 158, 32, 32, rgb (0xffc0392b));
        fillEll (g, 100, 158, 26, 26, head);
        g.setColour (rgb (0xffe2dccd));
        g.drawEllipse (ell (100, 158, 26, 26), 2.0f);
        fill (g, a.kickLugs, rgb (0xffe2dccd));
        fillEll (g, 100, 160, 11, 8, rgb (0xff3dbe6b).withAlpha (0.3f));
    }
    else if (idx == 1)   // Snare auf Dreibein, Spannreifen oben/unten, 5 Spannschrauben
    {
        stroke (g, a.snareStand, rgb (0xff8a929c), 3.0f);
        fill (g, a.snareShell, rgb (0xff2f6fd6));
        fill (g, a.snareHoopLow, rgb (0xffc9cdd3));
        fill (g, a.snareLugs, rgb (0xffd9dde2));
        fill (g, a.snareHoopTop, rgb (0xffc9cdd3));
        fillEll (g, 100, 146, 40, 9, head);
        g.setColour (rgb (0xffc9cdd3));
        g.drawEllipse (ell (100, 146, 40, 9), 2.0f);
    }
    else   // Hi-Hat-Becken: oberes schließt beim Schlag und blitzt
    {
        const float top = hot ? 119.0f : 114.0f;
        const Colour rim = rgb (0xffb58a1e);
        fillEll (g, 166, 122, 22, 4.5f, rgb (0xffe6c25a));
        g.setColour (rim);
        g.drawEllipse (ell (166, 122, 22, 4.5f), 1.5f);
        fillEll (g, 166, top, 22, 4.5f, hot ? rgb (0xffffe27a) : rgb (0xffe6c25a));
        g.setColour (rim);
        g.drawEllipse (ell (166, top, 22, 4.5f), 1.5f);
        fillEll (g, 166, top, 2.4f, 2.4f, rim);
    }

    // Arme, Stöcke, Schlägel, Hände: zwischen Ausholen und Treffer je nach Schlag; Snare abwechselnd links/rechts
    const auto p = [&]
    {
        const auto rest = pose (idx, false), down = pose (idx, true);
        const auto mix = [] (Point<float> a, Point<float> b, float k) { return a + (b - a) * k; };
        const auto blend = [&] (const Hand& r, const Hand& d, float k)
        { return Hand { mix (r.hand, d.hand, k), r.hasStick, mix (r.tip, d.tip, k) }; };
        // Kick und Hi-Hat: ein Schlagarm (rechts), die linke Hand bewegt sich mit; Snare: Arme im Wechsel
        const bool rightArm = idx != 1 || hitInfo.count % 2 == 1;
        const float kLeft = idx == 1 ? (rightArm ? 0.0f : strike) : strike;
        const float kRight = rightArm ? strike : 0.0f;
        return Pose { blend (rest.left, down.left, kLeft), blend (rest.right, down.right, kRight) };
    }();
    stroke (g, armPath ({ 74, 132 }, p.left.hand, -1.0f), f.skin, 12.0f);
    stroke (g, armPath ({ 126, 132 }, p.right.hand, 1.0f), f.skin, 12.0f);
    for (auto* hd : { &p.left, &p.right })
        if (hd->hasStick)
        {
            g.setColour (rgb (0xffc99a5b));
            g.drawLine (Line<float> (hd->hand, hd->tip), 4.5f);
        }
    if (idx == 0)
    {
        const auto m = ell (p.right.tip.x, p.right.tip.y, 8, 8);
        g.setColour (rgb (0xfff2efe6));
        g.fillEllipse (m);
        g.setColour (rgb (0xffb9b2a2));
        g.drawEllipse (m, 1.5f);
    }
    fillEll (g, p.left.hand.x, p.left.hand.y, 7.5f, 7.5f, f.dark);
    fillEll (g, p.right.hand.x, p.right.hand.y, 7.5f, 7.5f, f.dark);

    g.restoreState();
}

//==============================================================================
void PondScene::paint (Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const float w = bounds.getWidth(), h = bounds.getHeight();
    if (w < 1.0f || h < 1.0f)
        return;

    Path clip;
    clip.addRoundedRectangle (bounds, 12.0f);
    g.saveState();
    g.reduceClipRegion (clip);

    paintBackground (g, w, h);
    if (theme::isDark())   // Nacht über dem Teich: Landschaft dunkler, die Frösche bleiben hell
    {
        g.setColour (Colour (0xff0b1222).withAlpha (0.55f));
        g.fillRect (0.0f, 0.0f, w, h);
    }

    const float s = frogScale (w, h);
    const float svgBottom = h - bottomGap - labelHeight - labelGap;
    for (int i = 0; i < 3; ++i)
    {
        const float cx = w * frogCentre[i];
        paintFrog (g, i, AffineTransform::scale (s).translated (cx - 100.0f * s, svgBottom - 214.0f * s));

        g.setColour (theme::isDark() ? rgb (0xffd7efe4) : rgb (0xff0e4d3a));
        g.setFont (font (12.0f, Weight::bold));
        g.drawText (frogLook (i).name, Rectangle<float> (cx - 100.0f, svgBottom + labelGap, 200.0f, labelHeight),
                    Justification::centred, false);
    }

    g.restoreState();
}

//==============================================================================
// Drum-Pads
namespace
{
    Colour padColour (int i)
    {
        return i == 0 ? colour::kick : i == 1 ? colour::snare : colour::hihat;
    }
}

Rectangle<float> DrumPads::padBounds (int instrument) const
{
    auto r = getLocalBounds().toFloat().reduced (glowMargin);
    constexpr float gap = 8.0f;
    const float rowH = (r.getHeight() - gap) * 0.5f;
    if (instrument == 0)
        return r.removeFromTop (rowH);
    r.removeFromTop (rowH + gap);
    const float colW = (r.getWidth() - gap) * 0.5f;
    return instrument == 1 ? r.removeFromLeft (colW) : r.removeFromRight (colW);
}

int DrumPads::padAt (Point<float> p) const
{
    for (int i = 0; i < 3; ++i)
        if (padBounds (i).contains (p))
            return i;
    return -1;
}

float DrumPads::level (int i) const
{
    const double a = now - hitTime[(size_t) i];
    if (a < 0.0 || a > 4.0 * tickSeconds + 0.08)
        return 0.0f;
    const double rise = jlimit (0.0, 1.0, a / 0.08);
    const double fall = jlimit (0.0, 1.0, 1.0 - (a - 4.0 * tickSeconds) / 0.08);
    return (float) jmin (rise, fall);
}

void DrumPads::hit (int instrument, float velocity)
{
    ignoreUnused (velocity);
    if (instrument < 0 || instrument > 2)
        return;
    hitTime[(size_t) instrument] = now;
    repaint();
}

void DrumPads::tick (double timeSeconds)
{
    bool wasLit = false;
    for (int i = 0; i < 3; ++i)
        wasLit = wasLit || level (i) > 0.0f || now - hitTime[(size_t) i] < 0.4;
    now = timeSeconds;
    if (wasLit)
        repaint();
}

void DrumPads::setNotes (int kickNote, int snareNote, int hatNote)
{
    notes = { kickNote, snareNote, hatNote };
    repaint();
}

void DrumPads::paint (Graphics& g)
{
    static const char* names[3] = { "Kick", "Snare", "Hi-Hat" };
    const Colour base = colour::padBg, outer { 0xff23272e };

    for (int i = 0; i < 3; ++i)
    {
        const float L = level (i);
        const Colour c = padColour (i);
        const auto r = padBounds (i).translated (0.0f, 2.0f * L);   // sinkt 2 px ein
        constexpr float radius = 12.0f;

        if (L > 0.0f)
        {
            // box-shadow: 0 0 18px c88 (weicher Schein) und 0 0 0 2px c (Ring)
            constexpr int steps = 10;
            for (int k = steps; k >= 1; --k)
            {
                const float e = 2.0f + (float) k;
                const float fade = 1.0f - (float) k / (float) (steps + 1);
                g.setColour (c.withAlpha (0.53f * L * 0.22f * fade * fade));
                g.fillRoundedRectangle (r.expanded (e), radius + e);
            }
            g.setColour (c.withAlpha (L));
            g.fillRoundedRectangle (r.expanded (2.0f), radius + 2.0f);
        }

        g.setColour (base);
        g.fillRoundedRectangle (r, radius);

        if (L > 0.0f)
        {
            // radial-gradient(circle at 50% 40%, c, #23272E 75%)
            const Point<float> centre { r.getCentreX(), r.getY() + r.getHeight() * 0.4f };
            const float corner = std::hypot (r.getWidth() * 0.5f, r.getHeight() * 0.6f);
            ColourGradient grad (c.withAlpha (L), centre, outer.withAlpha (L), centre.translated (corner * 0.75f, 0.0f), true);
            g.setGradientFill (grad);
            g.fillRoundedRectangle (r, radius);
        }

        // Name + Note
        const float cy = r.getCentreY();
        g.setColour (Colours::white);
        g.setFont (font (15.0f, Weight::bold));
        g.drawText (names[i], Rectangle<float> (r.getX(), cy - 20.0f, r.getWidth(), 20.0f), Justification::centredBottom, false);
        g.setColour (colour::focusRing);   // #9AA3AE
        g.setFont (numberFont (11.0f, Weight::bold));
        const auto n = notes[(size_t) i];
        g.drawText (String (n) + " " + String::charToString ((juce_wchar) 0x00b7) + " " + noteName (n),
                    Rectangle<float> (r.getX(), cy + 4.0f, r.getWidth(), 16.0f), Justification::centredTop, false);

        // LED oben rechts
        drawLed (g, { r.getRight() - 16.0f, r.getY() + 14.0f }, 8.0f, colour::padLedOff.interpolatedWith (c, L), L > 0.5f);
    }
}

void DrumPads::mouseDown (const MouseEvent& e)
{
    pressed = padAt (e.position);
    if (pressed < 0)
        return;
    hit (pressed, 1.0f);
    if (onPadPressed)
        onPadPressed (pressed);
}

void DrumPads::mouseUp (const MouseEvent&)
{
    pressed = -1;
}
}
