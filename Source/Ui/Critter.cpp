#include "Critter.h"
#include "PbI18n.h"
#include "BinaryData.h"

using namespace juce;

namespace cb
{
//==============================================================================
namespace
{
    bool darkMode = false;
}

bool theme::isDark() noexcept   { return darkMode; }

void theme::apply (bool dark)
{
    darkMode = dark;
    namespace c = colour;
    const auto set = [dark] (Colour& target, uint32 light, uint32 night) { target = Colour (dark ? night : light); };
    // Text: dunkel wie die Faderhaus-App (Tinte/Kappe), Kontraste geprüft im HostTest (WCAG AA)
    set (c::text,         0xff16181b, 0xffe6e8eb);
    set (c::keyText,      0xff2a2e35, 0xffd3d5d9);
    set (c::muted,        0xff5b6068, 0xffabaeb4);
    set (c::muted2,       0xff6b7280, 0xffa3a7ae);
    set (c::card,         0xffffffff, 0xff27292c);
    set (c::cardBorder,   0xffeceef1, 0xff35383c);
    set (c::track,        0xfff1f2f4, 0xff313337);
    set (c::field,        0xfff4f5f7, 0xff303236);
    set (c::keyBorder,    0xffe3e6ea, 0xff43464b);
    set (c::keyHover,     0xfff7f8fa, 0xff33363a);
    set (c::keyHoverBorder, 0xffd5d9de, 0xff55585e);
    set (c::toggleOff,    0xffd5d9de, 0xff4a4d53);
    set (c::volOff,       0xffe3e6ea, 0xff43464b);
    set (c::focusRing,    0xff9aa3ae, 0xff9aa3ae);
    set (c::record,       0xffe5445f, 0xfff0566e);
    set (c::live,         0xff0fbf95, 0xff2fd3a9);
    set (c::newText,      0xff0b7a5e, 0xff4cc98a);
    set (c::newBg,        0xffe2f6ef, 0xff1d3a30);
    set (c::melodyNote,   0xff4c9bea, 0xff5aa7f0);
    set (c::melodyActive, 0xff86bdf4, 0xff9ccbf7);
    set (c::chordNote,    0xfff6c54e, 0xfff6c54e);
    set (c::chordActive,  0xffffd978, 0xffffd978);
    set (c::blackKey,     0xff2a2e35, 0xff141518);
    set (c::playhead,     0xffe5445f, 0xfff0566e);
    set (c::ledOff,       0xffa3a7ad, 0xff6d7076);
    set (c::padBg,        0xff1f2328, 0xff18191c);
    set (c::padLedOff,    0xff454b54, 0xff454b54);
    set (c::stripText,    0xff6e6140, 0xffd9c58f);
    set (c::blackKeyOff,  0xffa3a9b2, 0xff8e949c);
    set (c::page,         0xfff3f6fa, 0xff1c1d1f);
    set (c::scrollThumb,  0xffc9cdd3, 0xff55585e);
    set (c::selectedSoft, 0xffdcebfb, 0xff24405e);
    set (c::selectedBee,  0xfffce3a0, 0xff5a4a1e);
    set (c::ink,          0xff16181b, 0xff141518);
    c::shadow = Colour (dark ? 0xff000000 : 0xff101828);
}

Colour theme::live (Colour c)
{
    struct Token { uint32 light, dark; const Colour* now; };
    static const Token tokens[] = { { 0xff16181b, 0xffe6e8eb, &colour::text },  { 0xff2a2e35, 0xffd3d5d9, &colour::keyText },
                                    { 0xff5b6068, 0xffabaeb4, &colour::muted }, { 0xff6b7280, 0xffa3a7ae, &colour::muted2 } };
    for (const auto& t : tokens)
        if (c.getARGB() == t.light || c.getARGB() == t.dark)
            return *t.now;
    return c;
}

const AnimalStyle& style (Animal a)
{
    // accent, ink (aktiver Reiter, weißer Text), soft (zarte Tierfläche), pageBg (Seitenhintergrund)
    static const AnimalStyle light[numAnimals] = {
        { Colour (0xff1e88e5), Colour (0xff1565c0), Colour (0xffe3f0fc), Colour (0xfff3f6fa), "Hummingbird" },
        { Colour (0xffe0a526), Colour (0xff8a6210), Colour (0xfffbf3e1), Colour (0xfff8f6f1), "Bee" },
        { Colour (0xff3dbe6b), Colour (0xff1f7a41), Colour (0xffe6f4eb), Colour (0xfff3f7f4), "Frog" },
    };
    static const AnimalStyle dark[numAnimals] = {
        { Colour (0xff4fa3f0), Colour (0xff1565c0), Colour (0xff1f3347), Colour (0xff1b1d21), "Hummingbird" },
        { Colour (0xffe8b23a), Colour (0xff8a6210), Colour (0xff3a3122), Colour (0xff1e1d1b), "Bee" },
        { Colour (0xff4cc98a), Colour (0xff1f7a41), Colour (0xff1f3a2a), Colour (0xff1b1e1c), "Frog" },
    };
    return (darkMode ? dark : light)[jlimit (0, numAnimals - 1, (int) a)];
}

const QualityStyle& qualityStyle (int quality)
{
    static const QualityStyle q[3] = {
        { Colour (0xffe0a526), Colour (0xfff6c54e), Colour (0xfff4b731) },
        { Colour (0xff7c6cf0), Colour (0xffb4a9ff), Colour (0xff9b8cf2) },
        { Colour (0xffe5445f), Colour (0xffff8c9c), Colour (0xfff2788b) },
    };
    return q[jlimit (0, 2, quality)];
}

//==============================================================================
namespace
{
    struct Faces : public DeletedAtShutdown
    {
        ~Faces() override { instance = nullptr; }
        static inline Faces* instance = nullptr;

        static Faces& get()
        {
            if (instance == nullptr)
                instance = new Faces();
            return *instance;
        }

        Faces()
        {
            base = Typeface::createSystemTypefaceFor (HbFonts::Manropewght_ttf, (size_t) HbFonts::Manropewght_ttfSize);
            for (int i = 0; i < 4; ++i)
            {
                Typeface::Ptr t;
                if (base != nullptr)
                {
                    const FontVariableSetting setting { "wght", 500.0f + 100.0f * (float) i };
                    t = base->cloneWithVariableSettings (Span<const FontVariableSetting> (&setting, 1));
                }
                byWeight[(size_t) i] = t != nullptr ? t : base;
            }
        }

        Typeface::Ptr base;
        std::array<Typeface::Ptr, 4> byWeight;
    };

    Typeface::Ptr typeface (Weight w)
    {
        return Faces::get().byWeight[(size_t) jlimit (0, 3, ((int) w - 500) / 100)];
    }
}

Font font (float sizePx, Weight w)
{
    if (auto t = typeface (w))
        return Font (FontOptions (t).withPointHeight (sizePx));
    return Font (FontOptions().withPointHeight (sizePx).withStyle ((int) w >= 700 ? "Bold" : "Regular"));
}

Font numberFont (float sizePx, Weight w)
{
    auto f = font (sizePx, w);
    const FontFeatureSetting tnum { FontFeatureTag ("tnum"), 1 };
    f.setFeatureSetting (tnum);   // tabellarische Ziffern
    return f;
}

//==============================================================================
void drawSoftShadow (Graphics& g, Rectangle<float> r, float radius, float offsetY, float spread, float alpha)
{
    const int steps = jmax (1, roundToInt (spread));
    for (int i = steps; i >= 1; --i)
    {
        const float k = (float) i / (float) steps;
        g.setColour (colour::shadow.withAlpha (alpha * (1.0f - k) * (1.0f - k) * 2.0f / (float) steps));
        g.fillRoundedRectangle (r.translated (0.0f, offsetY).expanded ((float) i * 0.5f), radius + (float) i * 0.5f);
    }
}

void drawCard (Graphics& g, Rectangle<float> r, float radius)
{
    g.setColour (colour::shadow.withAlpha (0.04f));
    g.fillRoundedRectangle (r.translated (0.0f, 1.0f), radius);
    g.setColour (colour::card);
    g.fillRoundedRectangle (r, radius);
    g.setColour (colour::cardBorder);
    g.drawRoundedRectangle (r.reduced (0.5f), radius - 0.5f, 1.0f);
}

void drawPopover (Graphics& g, Rectangle<float> r)
{
    drawSoftShadow (g, r, 12.0f, 12.0f, 32.0f, 0.14f);
    g.setColour (colour::card);
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (colour::cardBorder);
    g.drawRoundedRectangle (r.reduced (0.5f), 11.5f, 1.0f);
}

void drawKey (Graphics& g, Rectangle<float> r, bool hover, bool down, float radius)
{
    if (down)
        r = r.withSizeKeepingCentre (r.getWidth() * 0.98f, r.getHeight() * 0.98f);
    g.setColour (hover ? colour::keyHover : colour::card);
    g.fillRoundedRectangle (r, radius);
    g.setColour (hover ? colour::keyHoverBorder : colour::keyBorder);
    g.drawRoundedRectangle (r.reduced (0.5f), radius - 0.5f, 1.0f);
}

void drawToggle (Graphics& g, Rectangle<float> r, bool on, Colour ink, float knobPos)
{
    const float h = r.getHeight();
    g.setColour (on ? ink : colour::toggleOff);
    g.fillRoundedRectangle (r, h * 0.5f);

    const float inset = h >= 24.0f ? 2.0f : 3.0f;
    const float knob = h - 2.0f * inset;
    const float t = knobPos >= 0.0f ? knobPos : (on ? 1.0f : 0.0f);
    const float x = r.getX() + inset + t * (r.getWidth() - knob - 2.0f * inset);
    const auto k = Rectangle<float> (x, r.getY() + inset, knob, knob);
    g.setColour (colour::shadow.withAlpha (0.2f));
    g.fillEllipse (k.translated (0.0f, 1.0f).expanded (0.5f));
    g.setColour (Colours::white);
    g.fillEllipse (k);
}

Colour badgeText (Colour accent)
{
    // Weiß nur, wenn es mindestens 3:1 erreicht (fette Ziffer); sonst dunkel
    const auto lum = [] (Colour c)
    {
        const auto f = [] (float v) { return v <= 0.03928f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * f (c.getFloatRed()) + 0.7152f * f (c.getFloatGreen()) + 0.0722f * f (c.getFloatBlue());
    };
    return 1.05f / (lum (accent) + 0.05f) >= 3.0f ? Colours::white : colour::ink;
}

void drawBadge (Graphics& g, Rectangle<float> r, int number, Colour accent)
{
    g.setColour (accent);
    g.fillEllipse (r);
    g.setColour (badgeText (accent));
    g.setFont (numberFont (12.0f, Weight::extraBold));
    g.drawText (String (number), r, Justification::centred, false);
}

void drawCardHeader (Graphics& g, Rectangle<float> inner, int number, const String& title, Colour accent)
{
    drawBadge (g, Rectangle<float> (inner.getX(), inner.getY(), 24.0f, 24.0f), number, accent);
    g.setColour (colour::text);
    g.setFont (font (14.0f, Weight::bold));
    g.drawText (title, Rectangle<float> (inner.getX() + 34.0f, inner.getY(), inner.getWidth() - 34.0f, 24.0f),
                Justification::centredLeft, false);
}

void drawChevron (Graphics& g, Rectangle<float> r, Colour c, float angle, float thickness)
{
    const float s = jmin (r.getWidth(), r.getHeight()) / 12.0f;
    Path p;
    p.startNewSubPath (3.0f, 4.5f);
    p.lineTo (6.0f, 7.5f);
    p.lineTo (9.0f, 4.5f);
    p.applyTransform (AffineTransform::rotation (angle, 6.0f, 6.0f)
                          .scaled (s)
                          .translated (r.getCentreX() - 6.0f * s, r.getCentreY() - 6.0f * s));
    g.setColour (c);
    g.strokePath (p, PathStrokeType (thickness * s, PathStrokeType::curved, PathStrokeType::rounded));
}

void drawLed (Graphics& g, Point<float> centre, float d, Colour c, bool glow)
{
    if (glow)
        for (int i = 4; i >= 1; --i)
        {
            g.setColour (c.withAlpha (0.10f));
            g.fillEllipse (Rectangle<float> (d + (float) i * 2.0f, d + (float) i * 2.0f).withCentre (centre));
        }
    g.setColour (c);
    g.fillEllipse (Rectangle<float> (d, d).withCentre (centre));
}

void drawChip (Graphics& g, Rectangle<float> r, Colour dot, const String& label, const String& value)
{
    g.setColour (colour::track);
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    auto inner = r.reduced (10.0f, 0.0f);
    g.setColour (dot);
    g.fillEllipse (Rectangle<float> (6.0f, 6.0f).withCentre ({ inner.getX() + 3.0f, inner.getCentreY() }));
    inner.removeFromLeft (12.0f);
    g.setColour (colour::muted);
    g.setFont (font (12.0f, Weight::semiBold));
    g.drawText (label, inner, Justification::centredLeft, false);
    if (value.isNotEmpty())
    {
        g.setColour (colour::text);
        g.setFont (numberFont (12.0f, Weight::bold));
        g.drawText (value, inner, Justification::centredRight, false);
    }
}

//==============================================================================
void drawIcon (Graphics& g, Icon icon, Rectangle<float> r, Colour c, float strokeWidth)
{
    Path p;
    bool fill = false;
    const auto svg = [&p] (const char* d) { p.addPath (Drawable::parseSVGPath (d)); };

    switch (icon)
    {
        case Icon::plug:      svg ("M9 3v5M15 3v5M6 8h12v3a6 6 0 0 1-12 0V8ZM12 17v4"); break;
        case Icon::gear:
            p.addEllipse (9.0f, 9.0f, 6.0f, 6.0f);
            svg ("M19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1Z");
            break;
        case Icon::scan:      svg ("M20 12a8 8 0 1 1-2.3-5.6M20 4v4h-4"); break;
        case Icon::download:  svg ("M12 3v12M7 10l5 5 5-5M5 21h14"); break;
        case Icon::play:      svg ("M8 5.5v13l10.5-6.5Z"); fill = true; break;
        case Icon::pause:     p.addRoundedRectangle (6.5f, 5.5f, 3.6f, 13.0f, 1.0f); p.addRoundedRectangle (13.9f, 5.5f, 3.6f, 13.0f, 1.0f); fill = true; break;
        case Icon::metronome: svg ("M9.5 3h5l4 18h-13ZM6.8 15h10.4M12 15l5.5-9"); break;
        case Icon::countIn:   svg ("M4 8h3v8M4 16h6M14 9a2.5 2.5 0 1 1 4 2L14 16h5"); break;
        case Icon::sliders:   svg ("M4 7h10M18 7h2M4 17h4M12 17h8M16 4.5v5M10 14.5v5"); break;
        case Icon::window:    svg ("M4 5h16v14H4ZM4 9h16"); break;
        case Icon::file:      svg ("M6 3h8l4 4v14H6ZM14 3v4h4M12 11v6M9 14l3 3 3-3"); break;
        case Icon::minus:     svg ("M5 12h14"); break;
        case Icon::plus:      svg ("M5 12h14M12 5v14"); break;
        case Icon::check:     svg ("M5 12.5l4.5 4.5L19 7"); break;
        case Icon::chevronLeft:  svg ("M14.5 6l-6 6 6 6"); break;
        case Icon::chevronRight: svg ("M9.5 6l6 6-6 6"); break;
        case Icon::up:        svg ("M6 15l6-6 6 6"); break;
        case Icon::down:      svg ("M6 9l6 6 6-6"); break;
        case Icon::trash:     svg ("M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13"); break;
        case Icon::mic:       svg ("M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3ZM6 11a6 6 0 0 0 12 0M12 17v4M9 21h6"); break;
    }

    const float s = jmin (r.getWidth(), r.getHeight()) / 24.0f;
    p.applyTransform (AffineTransform::scale (s).translated (r.getCentreX() - 12.0f * s, r.getCentreY() - 12.0f * s));
    g.setColour (c);
    if (fill)
        g.fillPath (p);
    else
        g.strokePath (p, PathStrokeType (strokeWidth * s, PathStrokeType::curved, PathStrokeType::rounded));
}

//==============================================================================
namespace
{
    const Path& svgPath (const char* d)
    {
        static std::map<const char*, Path> cache;
        auto it = cache.find (d);
        if (it == cache.end())
            it = cache.emplace (d, Drawable::parseSVGPath (d)).first;
        return it->second;
    }

    AffineTransform fitBox (Rectangle<float> box, float vw, float vh)
    {
        const float s = jmin (box.getWidth() / vw, box.getHeight() / vh);
        return AffineTransform::scale (s).translated (box.getCentreX() - vw * s * 0.5f, box.getCentreY() - vh * s * 0.5f);
    }

    /** strokePath mit Transformation skaliert die Strichbreite nicht mit: hier von Hand. */
    PathStrokeType scaledStroke (float width, const AffineTransform& t,
                                 PathStrokeType::JointStyle j = PathStrokeType::curved, PathStrokeType::EndCapStyle e = PathStrokeType::butt)
    {
        const float s = std::sqrt (std::abs (t.mat00 * t.mat11 - t.mat01 * t.mat10));
        return PathStrokeType (width * s, j, e);
    }

    void fillSvg (Graphics& g, const char* d, const AffineTransform& t, Colour c)
    {
        g.setColour (c);
        g.fillPath (svgPath (d), t);
    }
}

void drawHummingbird (Graphics& g, Rectangle<float> box, float wingAngle, float tilt)
{
    auto t = fitBox (box, 120.0f, 90.0f);
    if (tilt != 0.0f)
        t = AffineTransform::rotation (degreesToRadians (tilt), 60.0f, 45.0f).followedBy (t);

    const auto grad = [&t] (Colour a, Colour b, Point<float> p1, Point<float> p2)
    {
        return ColourGradient (a, p1.transformedBy (t), b, p2.transformedBy (t), false);
    };

    // Hinterflügel (gegenläufig, 45 %)
    const auto wing2 = AffineTransform::rotation (degreesToRadians (-wingAngle * 0.8f), 64.0f, 38.0f).followedBy (t);
    g.setGradientFill (grad (Colour (0xffcfe9ff), Colour (0xffc6b4ff), { 62.0f, 44.0f }, { 102.0f, 14.0f }));
    g.setOpacity (0.45f);
    g.fillPath (svgPath ("M62 40C68 24 84 14 102 14C92 24 80 36 68 44Z"), wing2);
    g.setOpacity (1.0f);

    fillSvg (g, "M84 52L103 68L95 57L108 60L88 47Z", t, Colour (0xff7b5ce6));
    g.setGradientFill (grad (Colour (0xff4fb8f5), Colour (0xff1e6fd9), { 38.0f, 28.0f }, { 92.0f, 60.0f }));
    g.fillPath (svgPath ("M44 32C60 28 82 38 92 52C84 62 62 62 49 52C41 46 38 36 44 32Z"), t);

    {
        Path belly;
        belly.addEllipse (53.0f, 46.0f, 26.0f, 10.0f);
        g.setColour (Colour (0xff9dd3fb).withAlpha (0.6f));
        g.fillPath (belly, t);
    }
    {
        Path head;
        head.addEllipse (33.5f, 25.5f, 25.0f, 25.0f);
        g.setColour (Colour (0xff4fb8f5));
        g.fillPath (head, t);
    }
    {
        Path beak;
        beak.startNewSubPath (34.5f, 39.5f);
        beak.lineTo (16.0f, 42.0f);
        g.setColour (Colour (0xff2a2e35));
        g.strokePath (beak, scaledStroke (2.6f, t, PathStrokeType::curved, PathStrokeType::rounded), t);
    }
    fillSvg (g, "M38 45Q44 54 55 48Q51 43 43 43Z", t, Colour (0xffe8508f));
    {
        Path eye, glint;
        eye.addEllipse (42.5f - 3.8f, 36.0f - 3.8f, 7.6f, 7.6f);
        glint.addEllipse (41.3f - 1.3f, 34.8f - 1.3f, 2.6f, 2.6f);
        g.setColour (Colour (0xff16181b));
        g.fillPath (eye, t);
        g.setColour (Colours::white);
        g.fillPath (glint, t);
    }

    // Vorderflügel (Drehung um die Flügelwurzel 66/40)
    const auto wing = AffineTransform::rotation (degreesToRadians (wingAngle), 66.0f, 40.0f).followedBy (t);
    g.setGradientFill (grad (Colour (0xffcfe9ff), Colour (0xffc6b4ff), { 58.0f, 44.0f }, { 102.0f, 6.0f }));
    g.fillPath (svgPath ("M58 40C62 20 80 6 102 6C92 18 80 32 66 44Z"), wing);
    {
        Path line;
        line.startNewSubPath (66.0f, 32.0f);
        line.cubicTo (72.0f, 22.0f, 82.0f, 15.0f, 92.0f, 12.0f);
        g.setColour (Colours::white.withAlpha (0.7f));
        g.strokePath (line, scaledStroke (1.6f, wing, PathStrokeType::curved, PathStrokeType::rounded), wing);
    }
}

void drawHummingbirdIcon (Graphics& g, Rectangle<float> r)
{
    const auto t = fitBox (r, 120.0f, 90.0f);
    fillSvg (g, "M84 52L103 68L95 57L108 60L88 47Z", t, Colour (0xff8e4fe0));
    fillSvg (g, "M44 32C60 28 82 38 92 52C84 62 62 62 49 52C41 46 38 36 44 32Z", t, Colour (0xff1e88e5));
    Path head;
    head.addEllipse (33.5f, 25.5f, 25.0f, 25.0f);
    g.setColour (Colour (0xff1e88e5));
    g.fillPath (head, t);
    Path beak;
    beak.startNewSubPath (34.5f, 39.5f);
    beak.lineTo (14.0f, 42.0f);
    g.setColour (Colour (0xff16181b));
    g.strokePath (beak, scaledStroke (5.0f, t, PathStrokeType::curved, PathStrokeType::rounded), t);
    fillSvg (g, "M58 40C62 20 80 6 102 6C92 18 80 32 66 44Z", t, Colour (0xff8e4fe0));
}

void drawBeeIcon (Graphics& g, Rectangle<float> r)
{
    const auto t = fitBox (r, 24.0f, 24.0f);
    Path body;
    body.addEllipse (6.0f, 9.0f, 14.0f, 10.0f);
    g.setColour (Colour (0xffe0a526));
    g.fillPath (body, t);
    Path stripes = svgPath ("M11 9.5v9M14.5 9.3v9.4");
    g.setColour (Colour (0xff16181b));
    g.strokePath (stripes, scaledStroke (1.8f, t), t);
    Path wing;
    wing.addEllipse (7.5f, 4.4f, 7.0f, 5.2f);
    g.setColour (Colour (0xffbfe3ff));
    g.fillPath (wing, t);
    g.setColour (Colour (0xff5b6068));
    g.strokePath (wing, scaledStroke (0.8f, t), t);
    Path head;
    head.addEllipse (3.9f, 10.4f, 5.2f, 5.2f);
    g.setColour (Colour (0xff16181b));
    g.fillPath (head, t);
}

void drawFrogIcon (Graphics& g, Rectangle<float> r)
{
    const auto t = fitBox (r, 24.0f, 24.0f);
    Path green;
    green.addEllipse (3.5f, 9.0f, 17.0f, 12.0f);
    green.addEllipse (4.8f, 5.3f, 6.4f, 6.4f);
    green.addEllipse (12.8f, 5.3f, 6.4f, 6.4f);
    g.setColour (Colour (0xff3dbe6b));
    g.fillPath (green, t);
    Path eyes;
    eyes.addEllipse (6.7f, 7.0f, 2.6f, 2.6f);
    eyes.addEllipse (14.7f, 7.0f, 2.6f, 2.6f);
    g.setColour (Colour (0xff16181b));
    g.fillPath (eyes, t);
    Path mouth = svgPath ("M8.5 16q3.5 2.5 7 0");
    g.strokePath (mouth, scaledStroke (1.3f, t, PathStrokeType::curved, PathStrokeType::rounded), t);
}

void drawBee (Graphics& g, Rectangle<float> box, Colour body, float wingScale)
{
    const auto t = fitBox (box, 64.0f, 52.0f);
    // Flügel (scaleY um die Flügelwurzel unten)
    for (auto [cx, cy, rx, ry, alpha] : { std::tuple<float, float, float, float, float> { 30.0f, 14.0f, 9.0f, 12.0f, 0.75f },
                                          { 39.0f, 15.0f, 7.0f, 10.0f, 0.6f } })
    {
        Path w;
        w.addEllipse (cx - rx, cy - ry, rx * 2.0f, ry * 2.0f);
        const auto wt = AffineTransform::scale (1.0f, wingScale, cx, cy + ry).followedBy (t);
        g.setColour (Colours::white.withAlpha (alpha));
        g.fillPath (w, wt);
        g.setColour (Colour (0xff9aa3ae));
        g.strokePath (w, scaledStroke (1.0f, wt), wt);
    }
    Path b;
    b.addEllipse (17.0f, 21.0f, 34.0f, 24.0f);
    g.setColour (body);
    g.fillPath (b, t);
    g.setColour (Colour (0xff16181b));
    g.strokePath (svgPath ("M30 22v22M38 22.5v21"), scaledStroke (4.0f, t), t);
    fillSvg (g, "M50 33l7 2-7 2z", t, Colour (0xff16181b));
    Path head, eye;
    head.addEllipse (8.0f, 22.0f, 18.0f, 18.0f);
    eye.addEllipse (11.6f, 26.6f, 4.8f, 4.8f);
    g.fillPath (head, t);
    g.setColour (Colours::white);
    g.fillPath (eye, t);
    g.setColour (Colour (0xff16181b));
    g.strokePath (svgPath ("M14 22q-4-8-9-8M18 22q0-8 4-11"), scaledStroke (1.5f, t, PathStrokeType::curved, PathStrokeType::rounded), t);
}

void drawAnimalLogo (Graphics& g, Rectangle<float> circle, Animal a)
{
    g.setColour (colour::field);
    g.fillEllipse (circle);
    switch (a)
    {
        case Animal::hummingbird: drawHummingbird (g, circle.withSizeKeepingCentre (34.0f, 26.0f)); break;
        case Animal::bee:         drawBee (g, circle.withSizeKeepingCentre (32.0f, 26.0f), Colour (0xfff4b731)); break;
        case Animal::frog:        drawFrogIcon (g, circle.withSizeKeepingCentre (28.0f, 28.0f)); break;
    }
}

//==============================================================================
String pitchClassName (int pc)
{
    static const char* en[] = { "C", "C\xe2\x99\xaf", "D", "D\xe2\x99\xaf", "E", "F", "F\xe2\x99\xaf", "G", "G\xe2\x99\xaf", "A", "A\xe2\x99\xaf", "B" };
    static const char* de[] = { "C", "C\xe2\x99\xaf", "D", "D\xe2\x99\xaf", "E", "F", "F\xe2\x99\xaf", "G", "G\xe2\x99\xaf", "A", "A\xe2\x99\xaf", "H" };
    const int i = ((pc % 12) + 12) % 12;
    return String::fromUTF8 (((pb::i18n::current() == pb::Language::german) ? de : en)[i]);
}

String noteName (int midi)
{
    if (midi < 0)
        return String::fromUTF8 ("\xe2\x80\x93");
    return pitchClassName (midi) + String (midi / 12);
}

String signedText (double value, int decimals, bool plusForPositive)
{
    const bool german = (pb::i18n::current() == pb::Language::german);
    const double rounded = decimals > 0 ? value : (double) roundToInt (value);
    auto text = decimals > 0 ? String (std::abs (rounded), decimals) : String (std::abs (roundToInt (rounded)));
    if (german)
        text = text.replaceCharacter ('.', ',');
    if (rounded < -1.0e-9)
        return String::fromUTF8 ("\xe2\x88\x92") + text;
    if (rounded > 1.0e-9 && plusForPositive)
        return "+" + text;
    return text;
}

String dbText (float db)
{
    return signedText (db, 1) + " dB";
}
}
