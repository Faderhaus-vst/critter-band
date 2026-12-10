#include "PianoRoll.h"
#include "Controls.h"

using namespace juce;
using namespace cb;

namespace
{
    /** Hell- und Dunkel-Wert einer Farbe der Notenrolle. */
    Colour pk (uint32 light, uint32 dark)   { return theme::pick (Colour (light), Colour (dark)); }
}

namespace
{
    bool isBlack (int pitch) { const int pc = ((pitch % 12) + 12) % 12; return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
    const Colour selectBlue { 0xff1e88e5 };
}

PianoRoll::PianoRoll (HummingbirdProcessor& p, Mode m) : processor (p), mode (m)
{
    setWantsKeyboardFocus (true);
    setOpaque (false);

    for (auto* bar : { &horizontal, &vertical })
    {
        bar->addListener (this);
        bar->setAutoHide (true);
        addAndMakeVisible (bar);
    }

    refresh();
}

PianoRoll::~PianoRoll()
{
    horizontal.removeListener (this);
    vertical.removeListener (this);
}

void PianoRoll::refresh()
{
    if (drag == Drag::move || drag == Drag::resize || drag == Drag::create || drag == Drag::erase || drag == Drag::chordTone)
        return;

    const auto& seq = processor.getSequence (track());
    const bool sameSize = seq.notes.size() == working.notes.size();
    const bool sameChords = seq.chords.size() == working.chords.size();
    working = seq;

    if (! sameSize)
        selected.assign (working.notes.size(), false);
    if (! sameChords)
    {
        selectedChords.clear();
        if (onChordSelectionChanged)
            onChordSelectionChanged();
    }

    updateScrollBars();
    repaint();
}

//==============================================================================
Rectangle<float> PianoRoll::rollArea() const noexcept
{
    return getLocalBounds().toFloat().withTrimmedLeft ((float) keyboardWidth).withTrimmedTop ((float) headerHeight())
                           .withTrimmedBottom ((float) scrollSize);
}

Rectangle<float> PianoRoll::stripArea() const noexcept
{
    return { (float) keyboardWidth, (float) rulerHeight, (float) getWidth() - (float) keyboardWidth, (float) stripHeight };
}

float PianoRoll::xForBeat (double beat) const noexcept
{
    return (float) keyboardWidth + (float) ((beat - scrollBeat) * pixelsPerBeat);
}

double PianoRoll::beatForX (float x) const noexcept
{
    return scrollBeat + (x - (float) keyboardWidth) / pixelsPerBeat;
}

float PianoRoll::yForPitch (int pitch) const noexcept
{
    return (float) headerHeight() + (float) ((topPitch - pitch) * rowHeight);
}

int PianoRoll::pitchForY (float y) const noexcept
{
    return (int) std::floor (topPitch - (y - (float) headerHeight()) / rowHeight) + 1;
}

Rectangle<float> PianoRoll::noteBounds (int pitch, double start, double length) const noexcept
{
    const float x0 = xForBeat (start), x1 = xForBeat (start + length);
    return { x0 + 1.0f, yForPitch (pitch) + 1.0f, jmax (3.0f, x1 - x0 - 3.0f), rowHeight - 2.0f };
}

Rectangle<float> PianoRoll::noteBounds (const hb::Note& n) const noexcept
{
    return noteBounds (n.pitch, n.start, n.length);
}

Rectangle<float> PianoRoll::chordBlock (const hb::ChordEvent& c) const noexcept
{
    const float x0 = xForBeat (c.start), x1 = xForBeat (c.end());
    return { x0 + 1.0f, (float) rulerHeight + 3.0f, jmax (4.0f, x1 - x0 - 2.0f), 22.0f };
}

Rectangle<float> PianoRoll::generateHint() const noexcept
{
    auto r = stripArea().reduced (4.0f, 3.0f);
    return r.withWidth (jmin (r.getWidth(), 160.0f));
}

double PianoRoll::barLength() const
{
    const auto [num, den] = processor.getTimeSignature();
    return 4.0 / (double) jmax (1, den) * (double) jmax (1, num);
}

int PianoRoll::noteAt (Point<float> pos, bool& onRightEdge) const
{
    onRightEdge = false;
    for (int i = (int) working.notes.size() - 1; i >= 0; --i)
    {
        const auto r = noteBounds (working.notes[(size_t) i]).expanded (0.0f, 1.0f);
        if (r.contains (pos))
        {
            onRightEdge = pos.x > r.getRight() - jmin (8.0f, r.getWidth() * 0.35f);
            return i;
        }
    }
    return -1;
}

int PianoRoll::chordToneAt (Point<float> pos, int& pitch) const
{
    pitch = -1;
    if (mode != Mode::chords || ! rollArea().contains (pos))
        return -1;
    for (int i = 0; i < (int) working.chords.size(); ++i)
    {
        const auto& c = working.chords[(size_t) i];
        for (int p : c.pitches())
            if (noteBounds (p, c.start, c.length).contains (pos))
            {
                pitch = p;
                return i;
            }
    }
    return -1;
}

int PianoRoll::chordAt (Point<float> pos) const
{
    if (mode != Mode::chords)
        return -1;
    for (int i = 0; i < (int) working.chords.size(); ++i)
    {
        const auto& c = working.chords[(size_t) i];
        if (chordBlock (c).contains (pos))
            return i;
        if (rollArea().contains (pos))
            for (int p : c.pitches())
                if (noteBounds (p, c.start, c.length).contains (pos))
                    return i;
    }
    return -1;
}

double PianoRoll::snap (double beat) const noexcept
{
    return grid > 0.0 ? std::round (beat / grid) * grid : beat;
}

int PianoRoll::snapPitch (int pitch) const
{
    // Noten rasten beim Ziehen und Anlegen auf Töne der Tonart (wie beim Analysieren)
    const int scaleType = processor.getKeyScale();
    if (! processor.getAutoCorrect() || scaleType == hb::scales::chromatic)
        return pitch;
    return jlimit (lowestPitch, highestPitch, hb::scales::nearest ((float) pitch, processor.getKeyRoot(), scaleType));
}

std::vector<int> PianoRoll::getSelectedOrAll() const
{
    std::vector<int> result;
    for (size_t i = 0; i < selected.size(); ++i)
        if (selected[i]) result.push_back ((int) i);
    if (result.empty())
        for (size_t i = 0; i < working.notes.size(); ++i)
            result.push_back ((int) i);
    return result;
}

bool PianoRoll::hasSelection() const
{
    return std::find (selected.begin(), selected.end(), true) != selected.end();
}

void PianoRoll::setSelectedChords (std::vector<int> s)
{
    selectedChords = std::move (s);
    repaint();
    if (onChordSelectionChanged)
        onChordSelectionChanged();
}

void PianoRoll::toggleChord (int index)
{
    auto it = std::find (selectedChords.begin(), selectedChords.end(), index);
    if (it != selectedChords.end())
        selectedChords.erase (it);
    else
        selectedChords.push_back (index);
    repaint();
    if (onChordSelectionChanged)
        onChordSelectionChanged();
}

void PianoRoll::setPlayhead (double beat, bool visible)
{
    if (std::abs (beat - playhead) < 1.0e-4 && visible == playheadVisible)
        return;

    playhead = beat;
    playheadVisible = visible;

    if (visible)
    {
        const auto area = rollArea();
        const float x = xForBeat (beat);
        if (x > area.getRight() - 20.0f || x < area.getX())
        {
            scrollBeat = jmax (0.0, beat - (area.getWidth() * 0.1) / pixelsPerBeat);
            updateScrollBars();
        }
    }
    repaint();
}

void PianoRoll::commit (const String& actionName)
{
    processor.setSequence (working, actionName, mode == Mode::chords, track());   // Bee: Akkorde folgen den Noten
    if (onSelectionChanged)
        onSelectionChanged();
}

//==============================================================================
void PianoRoll::zoomToFit()
{
    const auto area = rollArea();
    if (area.isEmpty())
        return;

    const double bar = barLength();
    int lo = 60, hi = 72;
    double end = 4.0 * bar;
    if (! working.notes.empty())
    {
        lo = 127; hi = 0; end = 0.0;
        for (const auto& n : working.notes)
        {
            lo = jmin (lo, n.pitch);
            hi = jmax (hi, n.pitch);
            end = jmax (end, n.end());
        }
        if (mode == Mode::chords)
            for (const auto& c : working.chords)
                for (int p : c.pitches())
                    lo = jmin (lo, p);
    }

    // mindestens zwei Oktaven, auf ganze Oktaven C..C
    lo = (lo / 12) * 12;
    hi = jmax (lo + 24, ((hi + 11) / 12) * 12);
    const int rows = hi - lo + 1;
    rowHeight = jlimit (9.0f, 22.0f, area.getHeight() / (float) rows);
    topPitch = hi + jmax (0.0, (area.getHeight() / rowHeight - rows) * 0.5);

    const double bars = jmax (4.0, std::ceil (end / bar - 1.0e-6));
    scrollBeat = 0.0;
    pixelsPerBeat = jlimit (12.0, 240.0, (double) area.getWidth() / (bars * bar));

    clampView();
    updateScrollBars();
    repaint();
}

void PianoRoll::clampView()
{
    const auto area = rollArea();
    const double visibleRows = area.getHeight() / rowHeight;
    topPitch = jlimit ((double) lowestPitch + visibleRows - 1.0, (double) highestPitch, topPitch);
    scrollBeat = jmax (0.0, scrollBeat);
}

void PianoRoll::updateScrollBars()
{
    const auto area = rollArea();
    const double totalBeats = jmax (working.lengthInBeats() + 8.0, scrollBeat + area.getWidth() / pixelsPerBeat, 16.0);
    horizontal.setRangeLimits (0.0, totalBeats, dontSendNotification);
    horizontal.setCurrentRange (scrollBeat, area.getWidth() / pixelsPerBeat, dontSendNotification);

    const double visibleRows = area.getHeight() / rowHeight;
    vertical.setRangeLimits (0.0, (double) (highestPitch - lowestPitch + 1), dontSendNotification);
    vertical.setCurrentRange (highestPitch - topPitch, visibleRows, dontSendNotification);
}

void PianoRoll::scrollBarMoved (ScrollBar* bar, double start)
{
    if (bar == &horizontal) scrollBeat = start;
    else                    topPitch = highestPitch - start;
    repaint();
}

void PianoRoll::resized()
{
    auto b = getLocalBounds();
    horizontal.setBounds (b.removeFromBottom (scrollSize).withTrimmedLeft (keyboardWidth).withTrimmedRight (scrollSize));
    vertical.setBounds (b.removeFromRight (scrollSize).withTrimmedTop (headerHeight()));

    if (fitOnResize && ! rollArea().isEmpty())
    {
        fitOnResize = false;
        zoomToFit();
    }
    clampView();
    updateScrollBars();
}

//==============================================================================
void PianoRoll::paintRows (Graphics& g, Rectangle<float> area, int keyRoot, int keyScale)
{
    // Zeilen: weiße Tasten hell, schwarze Tasten leicht dunkler getönt, Töne der Tonart zart in der Tierfarbe,
    // C-Zeilen etwas betont (Oktave sofort erkennbar). Alles bleibt hell genug, damit die Noten vorne stehen.
    const auto keyTint = Colour (30, 136, 229);   // wie im Entwurf auch bei Bee blau (Gelb gehört den Akkordtönen)
    const int top = (int) std::ceil (topPitch), bottom = pitchForY (area.getBottom()) - 1;
    for (int pitch = top; pitch >= bottom; --pitch)
    {
        const float y = yForPitch (pitch);
        const auto row = Rectangle<float> (area.getX(), y, area.getWidth(), rowHeight);
        const bool inKey = hb::scales::contains (pitch, keyRoot, keyScale);
        const bool black = isBlack (pitch);
        // Zeilen außerhalb der Tonart dürfen nicht die hellsten sein (sonst springt z.B. H in F-Dur ins Auge):
        // weiße Tasten neutral hellgrau, die Tonart legt nur einen zarten Blauton darüber
        g.setColour (black ? pk (0xffeceef2, 0xff242629) : pk (0xfff4f5f7, 0xff2a2c30));
        g.fillRect (row);
        if (inKey)
        {
            g.setColour (keyTint.withAlpha ((pitch % 12 == keyRoot % 12 ? 0.10f : 0.055f) * (theme::isDark() ? 1.8f : 1.0f)));
            g.fillRect (row);
        }
        if (pitch % 12 == 0)
        {
            g.setColour (theme::isDark() ? Colours::white.withAlpha (0.03f) : Colour (20, 24, 30).withAlpha (0.035f));   // C-Zeile betont
            g.fillRect (row);
        }
        // Trennlinie unter der Zeile: unter C (Oktavgrenze) kräftiger
        g.setColour (pitch % 12 == 0 ? pk (0xffc3c8cf, 0xff4a4e55) : pk (0xffe6e8ec, 0xff303237));
        g.fillRect (row.getX(), row.getBottom() - 1.0f, row.getWidth(), 1.0f);
    }

    // Raster: Takte klar, Schläge mittel, Unterteilungen (Raster) leicht
    const auto [num, den] = processor.getTimeSignature();
    const double beatLen = 4.0 / (double) jmax (1, den);
    const double bar = beatLen * (double) jmax (1, num);
    const double sub = grid > 0.0 && grid < beatLen ? grid : beatLen;
    const bool showSub = sub * pixelsPerBeat >= 7.0 && sub < beatLen;
    const double stepLen = showSub ? sub : beatLen;
    const double first = std::floor (scrollBeat / stepLen) * stepLen;
    const double last = beatForX (area.getRight());
    const auto barColour  = mode == Mode::chords ? pk (0xffb9ae8c, 0xff7d7356) : pk (0xffaab1bb, 0xff6b717a);
    const auto beatColour = mode == Mode::chords ? pk (0xffd9d2bd, 0xff4f4a3a) : pk (0xffd3d7dd, 0xff45494f);
    const auto subColour  = mode == Mode::chords ? pk (0xffece8dc, 0xff38352d) : pk (0xffe9ebef, 0xff33363b);
    for (double b = first; b <= last + 1.0e-9; b += stepLen)
    {
        const float x = xForBeat (b);
        if (x < area.getX() - 0.5f)
            continue;
        const bool isBar = std::abs (std::remainder (b, bar)) < 1.0e-4;
        const bool isBeat = std::abs (std::remainder (b, beatLen)) < 1.0e-4;
        if (! isBar && ! isBeat && ! showSub)
            continue;
        if (! isBar && isBeat && pixelsPerBeat < 10.0)
            continue;
        g.setColour (isBar ? barColour : isBeat ? beatColour : subColour);
        g.fillRect (x - (isBar ? 0.25f : 0.0f), (float) rulerHeight, isBar ? 1.5f : 1.0f, area.getBottom() - (float) rulerHeight);
    }
}

void PianoRoll::paintKeyboard (Graphics& g, int keyRoot, int keyScale, const std::array<int, 128>& sounding)
{
    const auto area = rollArea();
    const int top = (int) std::ceil (topPitch), bottom = pitchForY (area.getBottom()) - 1;
    Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (Rectangle<int> (0, headerHeight(), keyboardWidth, (int) area.getHeight()));

    for (int pitch = jmin (127, top); pitch >= jmax (0, bottom); --pitch)
    {
        const float y = yForPitch (pitch);
        const bool black = isBlack (pitch);
        const auto key = Rectangle<float> (0.0f, y, (float) keyboardWidth - 4.0f, rowHeight);
        const int sound = sounding[(size_t) pitch];   // 0 nichts, 1 Melodie, 2 Akkord
        Path p;
        p.addRoundedRectangle (key.getX(), key.getY(), key.getWidth(), key.getHeight(), 4.0f, 4.0f, false, true, false, true);

        if (sound > 0)
        {
            const auto c = sound == 1 ? colour::melodyNote : colour::chordNote;
            for (int i = 3; i >= 1; --i)
            {
                g.setColour (c.withAlpha (0.14f));
                g.fillRoundedRectangle (key.expanded ((float) i * 2.0f), 5.0f);
            }
            g.setColour (c);
        }
        else
            g.setColour (black ? colour::blackKey : pk (0xffffffff, 0xff3a3d42));
        g.fillPath (p);
        if (sound == 0)
        {
            g.setColour (black ? colour::blackKey : pk (0xfff0f1f3, 0xff2e3034));
            g.fillRect (key.withTop (key.getBottom() - 1.0f));
        }

        auto label = key.withTrimmedLeft (black ? 6.0f : 14.0f);
        if (hb::scales::contains (pitch, keyRoot, keyScale))
        {
            g.setColour (sound > 0 ? colour::ink : cb::style (Animal::hummingbird).accent);
            g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre ({ label.getX() + 2.0f, label.getCentreY() }));
        }
        label.removeFromLeft (7.0f);
        if (rowHeight >= 8.0f)
        {
            g.setColour (sound > 0 ? Colour (0xff16181b) : black ? Colour (0xffc9cdd3) : colour::muted);
            g.setFont (font (jlimit (7.5f, 9.5f, rowHeight * 0.55f), Weight::bold));
            g.drawText (noteName (pitch), label, Justification::centredLeft, false);
        }
    }
}

void PianoRoll::paintRuler (Graphics& g, int keyRoot, int keyScale)
{
    const auto band = Rectangle<float> ((float) keyboardWidth, 0.0f, (float) getWidth() - (float) keyboardWidth, (float) rulerHeight);
    g.setColour (pk (0xfffafbfc, 0xff222427));
    g.fillRect (band);
    g.setColour (colour::cardBorder);
    g.fillRect (band.withTop (band.getBottom() - 1.0f));

    // Taktnummern
    const double bar = barLength();
    const int firstBar = (int) std::floor (scrollBeat / bar);
    g.setFont (numberFont (11.0f, Weight::bold));
    for (int b = firstBar;; ++b)
    {
        const float x = xForBeat (b * bar);
        if (x > band.getRight())
            break;
        if (x >= band.getX() - 0.5f)
        {
            g.setColour (mode == Mode::chords ? pk (0xffcfc9b6, 0xff5a5545) : pk (0xffc9cdd3, 0xff4a4e55));
            g.fillRect (x, 0.0f, 1.0f, band.getHeight());
            g.setColour (colour::muted);
            g.drawText (String (b + 1), Rectangle<float> (x + 6.0f, 0.0f, 40.0f, band.getHeight()), Justification::centredLeft, false);
        }
    }

    // Startpunkt fürs Abspielen
    if (startBeat > 0.0)
    {
        const float x = xForBeat (startBeat);
        Path flag;
        flag.addTriangle (x, band.getBottom() - 8.0f, x + 7.0f, band.getBottom() - 4.0f, x, band.getBottom());
        g.setColour (colour::muted);
        g.fillPath (flag);
    }

    // Legende rechtsbündig, mit eigenem Grund (überdeckt keine Taktnummer halb)
    struct Item { Colour fill, edge; String text; };
    std::vector<Item> items { { colour::melodyNote, colour::melodyNote, pb::tr ("cb.roll.sung") } };
    if (mode == Mode::chords)
        items.push_back ({ colour::chordNote, colour::chordNote, pb::tr ("cb.roll.chords") });
    items.push_back ({ Colour (30, 136, 229).withAlpha (0.16f), Colour (30, 136, 229).withAlpha (0.35f), keyName (keyRoot, keyScale) });

    const auto f = font (10.5f, Weight::bold);
    float total = 0.0f;
    for (const auto& it : items)
        total += 18.0f + GlyphArrangement::getStringWidth (f, it.text) + 10.0f;
    auto legend = Rectangle<float> (band.getRight() - total - 6.0f - (float) scrollSize, 0.0f, total + 6.0f, band.getHeight() - 1.0f);
    const auto rulerBg = pk (0xfffafbfc, 0xff222427);
    g.setGradientFill (ColourGradient (rulerBg.withAlpha (0.0f), legend.getX() - 16.0f, 0.0f, rulerBg, legend.getX(), 0.0f, false));
    g.fillRect (legend.withX (legend.getX() - 16.0f).withWidth (16.0f));
    g.setColour (rulerBg);
    g.fillRect (legend);
    float x = legend.getX() + 4.0f;
    g.setFont (f);
    for (const auto& it : items)
    {
        const auto swatch = Rectangle<float> (x, band.getCentreY() - 4.0f, 14.0f, 8.0f);
        g.setColour (it.fill);
        g.fillRoundedRectangle (swatch, 2.0f);
        if (it.edge != it.fill)
        {
            g.setColour (it.edge);
            g.drawRoundedRectangle (swatch, 2.0f, 1.0f);
        }
        x += 18.0f;
        const float w = GlyphArrangement::getStringWidth (f, it.text);
        g.setColour (colour::muted);
        g.drawText (it.text, Rectangle<float> (x, 0.0f, w + 2.0f, band.getHeight()), Justification::centredLeft, false);
        x += w + 10.0f;
    }
}

void PianoRoll::paintStrip (Graphics& g)
{
    const auto strip = stripArea();
    g.setColour (pk (0xfffbf8f0, 0xff2a2722));
    g.fillRect (strip);
    g.setColour (colour::cardBorder);
    g.fillRect (strip.withTop (strip.getBottom() - 1.0f));

    // Ecke links: "AKKORD"
    g.setColour (pk (0xfffbf8f0, 0xff2a2722));
    g.fillRect (0.0f, strip.getY(), (float) keyboardWidth, strip.getHeight());
    g.setColour (colour::stripText);
    g.setFont (font (9.5f, Weight::extraBold).withExtraKerningFactor (0.08f));
    g.drawText (pb::tr ("cb.roll.chordCap"), Rectangle<float> (0.0f, strip.getY(), (float) keyboardWidth - 4.0f, strip.getHeight()),
                Justification::centred, false);

    Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (strip.toNearestInt());

    if (working.chords.empty())
    {
        // vor dem Generieren: gestrichelter Hinweis
        const auto hint = generateHint();
        Path outline;
        outline.addRoundedRectangle (hint, 5.0f);
        Path dashed;
        const float dashes[] = { 4.0f, 3.0f };
        PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (hoverChord == -2 ? pk (0xfffbf3e1, 0xff3a3122) : Colours::transparentWhite);
        g.fillRoundedRectangle (hint, 5.0f);
        g.setColour (pk (0xffc9b98a, 0xff8a7a4e));
        g.fillPath (dashed);
        g.setColour (colour::stripText);
        g.setFont (font (11.0f, Weight::bold));
        g.drawText (pb::tr ("cb.bee.makeChords"), hint, Justification::centred, false);
        return;
    }

    for (int i = 0; i < (int) working.chords.size(); ++i)
    {
        const auto& c = working.chords[(size_t) i];
        const auto r = chordBlock (c);
        if (r.getRight() < strip.getX() || r.getX() > strip.getRight())
            continue;
        const bool sel = std::find (selectedChords.begin(), selectedChords.end(), i) != selectedChords.end();
        const bool active = playheadVisible && playhead >= c.start && playhead < c.end();
        const bool wide = r.getWidth() >= 34.0f;

        if (c.isEmpty())
        {
            Path outline, dashed;
            outline.addRoundedRectangle (r.reduced (0.5f), 5.0f);
            const float dashes[] = { 3.0f, 2.5f };
            PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
            if (sel)
            {
                g.setColour (colour::selectedSoft);
                g.fillRoundedRectangle (r, 5.0f);
            }
            g.setColour (sel ? selectBlue : colour::keyHoverBorder);
            g.fillPath (dashed);
            g.setColour (colour::stripText);
            g.setFont (font (11.0f, Weight::bold));
            g.drawText ("+", r, Justification::centred, false);
            continue;
        }

        g.setColour (sel ? colour::selectedSoft : active ? colour::card : colour::card.withAlpha (0.6f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (sel ? selectBlue : i == hoverChord ? colour::keyHoverBorder : colour::cardBorder);
        g.drawRoundedRectangle (r.reduced (sel ? 1.0f : 0.5f), 5.0f, sel ? 2.0f : 1.0f);

        auto inner = r.reduced (wide ? 5.0f : 2.0f, 0.0f);
        if (wide)
        {
            g.setColour (qualityStyle (hb::harmony::qualityOf (c.quality)).c);
            g.fillEllipse (Rectangle<float> (6.0f, 6.0f).withCentre ({ inner.getX() + 3.0f, inner.getCentreY() }));
            inner.removeFromLeft (11.0f);
        }
        g.setColour (colour::text);
        g.setFont (font (wide ? 11.0f : 10.0f, Weight::bold));
        Graphics::ScopedSaveState clipName (g);
        g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
        String label;
        if (c.quality >= 0)
            label = wide ? chordName (c.root, c.quality) : pitchClassName (c.root);
        else
        {
            // von Hand verschoben, keine bekannte Art: die Töne nennen
            StringArray names;
            for (int p : c.pitches())
                names.addIfNotAlreadyThere (pitchClassName (p));
            label = names.joinIntoString (String::fromUTF8 ("\xc2\xb7"));
        }
        g.drawText (label, wide ? inner.withWidth (inner.getWidth() + 40.0f) : inner,
                    wide ? Justification::centredLeft : Justification::centred, false);
    }
}

void PianoRoll::paintNote (Graphics& g, const hb::Note& n, bool sel, bool hovered, bool active)
{
    const auto r = noteBounds (n);
    const auto& st = cb::style (mode == Mode::chords ? Animal::bee : Animal::hummingbird);

    if (active)
    {
        for (int i = 3; i >= 1; --i)
        {
            g.setColour (colour::melodyNote.withAlpha (0.16f));
            g.fillRoundedRectangle (r.expanded (2.0f + (float) i * 2.5f), 5.0f);
        }
        g.setColour (colour::card);
        g.fillRoundedRectangle (r.expanded (2.0f), 4.0f);
    }
    else
    {
        g.setColour (Colours::black.withAlpha (0.18f));
        g.fillRoundedRectangle (r.translated (0.0f, 1.0f), 3.0f);
    }

    g.setColour (active ? colour::melodyActive : hovered ? colour::melodyNote.brighter (0.12f) : colour::melodyNote);
    g.fillRoundedRectangle (r, 3.0f);
    if (sel)
    {
        g.setColour (mode == Mode::chords ? selectBlue : st.ink);
        g.drawRoundedRectangle (r.reduced (1.0f), 3.0f, 2.0f);
    }

    if (r.getWidth() >= 30.0f && rowHeight >= 11.0f)
    {
        g.setColour (Colour (0xff0b2e55));
        g.setFont (font (jmin (10.0f, rowHeight * 0.6f), Weight::bold));
        g.drawText (noteName (n.pitch), r.withTrimmedLeft (5.0f), Justification::centredLeft, true);
    }
}

void PianoRoll::paint (Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    const auto area = rollArea();
    const int keyRoot = processor.getKeyRoot(), keyScale = processor.getKeyScale();

    Graphics::ScopedSaveState frame (g);
    {
        Path clip;
        clip.addRoundedRectangle (bounds, 12.0f);
        g.reduceClipRegion (clip);
    }
    g.setColour (pk (0xfffafbfc, 0xff222427));
    g.fillRect (bounds);

    // klingende Töne (Abspielkopf) für die Klaviatur
    std::array<int, 128> sounding {};
    const double head = recordingActive ? -1.0 : playhead;
    if (playheadVisible)
    {
        for (const auto& n : working.notes)
            if (head >= n.start && head < n.end())
                sounding[(size_t) jlimit (0, 127, n.pitch)] = 1;
        if (mode == Mode::chords)
            for (const auto& c : working.chords)
                if (head >= c.start && head < c.end())
                    for (int p : c.pitches())
                        if (sounding[(size_t) jlimit (0, 127, p)] == 0)
                            sounding[(size_t) jlimit (0, 127, p)] = 2;
    }

    {
        Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (area.withTop ((float) rulerHeight).toNearestInt());
        paintRows (g, area, keyRoot, keyScale);
    }

    paintRuler (g, keyRoot, keyScale);
    if (mode == Mode::chords)
        paintStrip (g);
    paintKeyboard (g, keyRoot, keyScale, sounding);
    g.setColour (colour::cardBorder);
    g.fillRect ((float) keyboardWidth - 0.5f, 0.0f, 1.0f, bounds.getHeight());

    {
        Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (area.toNearestInt());

        // Akkordtöne (gelb, unter der Melodie)
        if (mode == Mode::chords)
            for (int i = 0; i < (int) working.chords.size(); ++i)
            {
                const auto& c = working.chords[(size_t) i];
                const bool sel = std::find (selectedChords.begin(), selectedChords.end(), i) != selectedChords.end();
                const bool active = playheadVisible && head >= c.start && head < c.end();
                for (int p : c.pitches())
                {
                    const auto r = noteBounds (p, c.start, c.length);
                    if (r.getRight() < area.getX() || r.getX() > area.getRight())
                        continue;
                    if (active)
                        for (int k = 3; k >= 1; --k)
                        {
                            g.setColour (colour::chordNote.withAlpha (0.18f));
                            g.fillRoundedRectangle (r.expanded ((float) k * 2.5f), 5.0f);
                        }
                    g.setColour ((active ? colour::chordActive : colour::chordNote).withAlpha (active || sel ? 1.0f : 0.85f));
                    g.fillRoundedRectangle (r, 3.0f);
                    if (sel)
                    {
                        g.setColour (selectBlue);
                        g.drawRoundedRectangle (r.reduced (1.0f), 3.0f, 2.0f);
                    }
                }
            }

        // Melodie
        for (int i = 0; i < (int) working.notes.size(); ++i)
        {
            const auto& n = working.notes[(size_t) i];
            const auto r = noteBounds (n);
            if (r.getRight() < area.getX() || r.getX() > area.getRight())
                continue;
            const bool active = playheadVisible && head >= n.start && head < n.end();
            paintNote (g, n, i < (int) selected.size() && selected[(size_t) i], i == hoverNote, active);
        }

        // gesungene Linie während der Aufnahme
        if (recordingActive && recordTrail.size() > 1)
        {
            Path line;
            bool drawing = false;
            for (const auto& pt : recordTrail)
            {
                if (pt.y <= 0.0f) { drawing = false; continue; }
                const float x = xForBeat (pt.x);
                const float y = yForPitch (0) + (float) (0.0 - pt.y) * rowHeight + rowHeight * 0.5f;
                if (! drawing) line.startNewSubPath (x, y);
                else           line.lineTo (x, y);
                drawing = true;
            }
            g.setColour (colour::record.withAlpha (0.8f));
            g.strokePath (line, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }

        // Radiergummi: gerade gelöschte Noten kurz rot zeigen
        for (const auto& r : erasedRects)
        {
            g.setColour (colour::record.withAlpha (0.18f));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (colour::record.withAlpha (0.7f));
            g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.2f);
        }

        if (drag == Drag::select)
        {
            g.setColour (selectBlue.withAlpha (0.10f));
            g.fillRect (selectionRect);
            g.setColour (selectBlue.withAlpha (0.6f));
            g.drawRect (selectionRect, 1.0f);
        }

        if (working.notes.empty() && ! recordingActive)
        {
            g.setColour (colour::muted);
            g.setFont (font (13.0f, Weight::semiBold));
            g.drawText (pb::tr ("cb.roll.empty"), area, Justification::centred, false);
        }
    }

    // Abspielkopf (rot, 2 px) mit Kolibri
    const bool showHead = playheadVisible || recordingActive;
    const double headBeat = recordingActive ? recordHead : playhead;
    const float hx = xForBeat (headBeat);
    if (showHead && hx >= area.getX() && hx <= area.getRight())
    {
        g.setColour (colour::playhead.withAlpha (0.25f));
        g.fillRect (hx - 2.0f, 0.0f, 6.0f, area.getBottom());
        g.setColour (colour::playhead);
        g.fillRect (hx - 1.0f, 0.0f, 2.0f, area.getBottom());

        if (mode == Mode::melody)
        {
            int current = -1;
            for (const auto& n : working.notes)
                if (headBeat >= n.start && headBeat < n.end())
                    current = n.pitch;
            const float y = current >= 0 ? yForPitch (current) - 38.0f : area.getY() + 160.0f;
            const float wing = (float) std::sin (time * MathConstants<double>::twoPi / 0.1) * 18.0f - 2.0f;
            drawHummingbird (g, Rectangle<float> (hx - 28.0f, jlimit (area.getY(), area.getBottom() - 45.0f, y), 60.0f, 45.0f), wing);
        }
    }
}

//==============================================================================
void PianoRoll::setRecording (bool active, double headBeat, double seconds)
{
    if (active && ! recordingActive)
        recordTrail.clear();

    if (active == recordingActive && std::abs (headBeat - recordHead) < 1.0e-4)
        return;

    recordingActive = active;
    recordHead = headBeat;
    recordSeconds = seconds;

    if (active)
    {
        const auto area = rollArea();
        if (xForBeat (headBeat) > area.getRight() - 30.0f)
        {
            scrollBeat = jmax (0.0, headBeat - area.getWidth() * 0.6 / pixelsPerBeat);
            updateScrollBars();
        }
    }
    else
        recordTrail.clear();

    repaint();
}

double PianoRoll::getVisibleRows() const
{
    return rollArea().getHeight() / rowHeight;
}

void PianoRoll::setTime (double seconds)
{
    const double dt = followTime < 0.0 ? 0.0 : jlimit (0.0, 0.2, seconds - followTime);
    followTime = seconds;
    time = seconds;

    if (followTop >= 0.0)
    {
        topPitch += (followTop - topPitch) * (1.0 - std::exp (-dt / 0.35));
        if (std::abs (followTop - topPitch) < 0.02)
        {
            topPitch = followTop;
            followTop = -1.0;
        }
        clampView();
        updateScrollBars();
        repaint();
    }
    else if (playheadVisible || recordingActive)
        repaint();
}

void PianoRoll::pushRecordingPoint (double beat, float midi)
{
    if (recordTrail.size() > 20000)
        recordTrail.erase (recordTrail.begin(), recordTrail.begin() + 5000);
    recordTrail.push_back ({ (float) beat, midi });

    // Tonbereich folgt dem Gesang: nur so weit rollen, dass der Ton mit 3 Halbtönen Rand sichtbar ist
    if (midi > 0.0f && drag != Drag::scrollPitch && (bool) processor.uiState.getProperty ("pitchFollow", true))
    {
        const double rows = rollArea().getHeight() / rowHeight;
        const double margin = jmin (3.0, rows * 0.25);
        const double base = followTop >= 0.0 ? followTop : topPitch;
        if (midi + margin > base)
            followTop = midi + margin;
        else if (midi - margin < base - rows + 1.0)
            followTop = midi - margin + rows - 1.0;
    }
}

//==============================================================================
void PianoRoll::mouseDown (const MouseEvent& e)
{
    grabKeyboardFocus();
    const auto pos = e.position;
    dragStart = pos;
    dragChanged = false;

    // Akkordleiste (Bee)
    if (mode == Mode::chords && stripArea().contains (pos))
    {
        if (working.chords.empty())
        {
            if (generateHint().contains (pos) && onGenerate)
                onGenerate();
            return;
        }
        if (const int c = chordAt (pos); c >= 0)
            toggleChord (c);
        return;
    }

    if (pos.y < (float) rulerHeight && pos.x > (float) keyboardWidth)
    {
        drag = Drag::ruler;
        startBeat = jmax (0.0, snap (beatForX (pos.x)));
        repaint();
        return;
    }

    // Notenrand (Tastatur links): Ziehen rollt den Tonbereich
    if (pos.x < (float) keyboardWidth && pos.y >= (float) headerHeight())
    {
        drag = Drag::scrollPitch;
        dragTopStart = topPitch;
        followTop = -1.0;
        setMouseCursor (MouseCursor::UpDownResizeCursor);
        return;
    }

    if (! rollArea().contains (pos))
        return;

    bool edge = false;
    const int hit = noteAt (pos, edge);

    // Akkordton angeklickt: ziehen verschiebt ihn, ohne Ziehen wählt der Klick den Akkord
    if (hit < 0 && ! e.mods.isPopupMenu())
    {
        int tone = -1;
        if (const int c = chordToneAt (pos, tone); c >= 0)
        {
            drag = Drag::chordTone;
            dragChord = c;
            dragTonePitch = tone;
            dragToneOrigin = working.chords[(size_t) c].pitches();
            return;
        }
        if (const int c = chordAt (pos); c >= 0)
        {
            toggleChord (c);
            return;
        }
    }

    if (e.mods.isPopupMenu())
    {
        // Rechte Taste: Radiergummi (Klick löscht die Note darunter, Ziehen löscht fortlaufend; Undo beim Loslassen)
        drag = Drag::erase;
        erasedRects.clear();
        lastErasePos = pos;
        eraseAlong (pos, pos);
        return;
    }

    if (hit < 0 && ! e.mods.isShiftDown() && ! e.mods.isCommandDown())
    {
        // Edit Mode: Klick ins Leere setzt eine Note am Raster; Ziehen nach rechts macht sie länger
        hb::Note n;
        n.pitch = snapPitch (jlimit (lowestPitch, highestPitch, pitchForY (pos.y)));
        n.start = jmax (0.0, grid > 0.0 ? std::floor (beatForX (pos.x) / grid) * grid : beatForX (pos.x));
        n.length = grid > 0.0 ? grid : 0.25;
        n.velocity = 100;
        working.notes.push_back (n);
        std::fill (selected.begin(), selected.end(), false);
        selected.push_back (true);
        createdNote = (int) working.notes.size() - 1;
        drag = Drag::create;
        processor.playNotes (0, { n.pitch }, 100, 0.25);
        repaint();
        if (onSelectionChanged)
            onSelectionChanged();
        return;
    }

    if (hit < 0)
    {
        if (! e.mods.isShiftDown())
            std::fill (selected.begin(), selected.end(), false);
        drag = Drag::select;
        selectionRect = { pos, pos };
        repaint();
        return;
    }

    if (e.mods.isShiftDown() || e.mods.isCommandDown())
        selected[(size_t) hit] = ! selected[(size_t) hit];
    else if (! selected[(size_t) hit])
    {
        std::fill (selected.begin(), selected.end(), false);
        selected[(size_t) hit] = true;
    }

    drag = edge ? Drag::resize : Drag::move;
    dragOrigin = working.notes;
    dragBeatOffset = working.notes[(size_t) hit].start;
    repaint();

    if (onSelectionChanged)
        onSelectionChanged();
}

void PianoRoll::mouseDrag (const MouseEvent& e)
{
    const auto pos = e.position;

    if (drag == Drag::scrollPitch)
    {
        topPitch = dragTopStart + (pos.y - dragStart.y) / rowHeight;
        clampView();
        updateScrollBars();
        repaint();
        return;
    }

    if (drag == Drag::ruler)
    {
        startBeat = jmax (0.0, snap (beatForX (pos.x)));
        repaint();
        return;
    }

    if (drag == Drag::select)
    {
        selectionRect = Rectangle<float> (dragStart, pos);
        for (size_t i = 0; i < working.notes.size(); ++i)
            if (noteBounds (working.notes[i]).intersects (selectionRect))
                selected[i] = true;
        repaint();
        return;
    }

    if (drag == Drag::chordTone)
    {
        if (! isPositiveAndBelow (dragChord, (int) working.chords.size()) || e.getDistanceFromDragStart() < 3)
            return;
        auto& c = working.chords[(size_t) dragChord];
        const int delta = (int) std::lround ((dragStart.y - pos.y) / rowHeight);
        int target = jlimit (lowestPitch, highestPitch, dragTonePitch + delta);
        if (processor.getKeyScale() != hb::scales::chromatic)
            target = hb::scales::nearest ((float) target, processor.getKeyRoot(), processor.getKeyScale());   // rastet in die Tonart
        auto tones = dragToneOrigin;
        for (auto& t : tones)
            if (t == dragTonePitch) { t = target; break; }
        std::sort (tones.begin(), tones.end());
        tones.erase (std::unique (tones.begin(), tones.end()), tones.end());
        c.custom = tones;
        auto all = tones;
        if (c.melody >= 0)
            all.push_back (c.melody);
        const auto [r, q] = hb::sequence::identifyChord (all);   // Akkordleiste zeigt, welcher Akkord es jetzt ist
        c.root = r;
        c.quality = q;
        dragChanged = target != dragTonePitch;
        repaint();
        return;
    }

    if (drag == Drag::erase)
    {
        eraseAlong (lastErasePos, pos);
        lastErasePos = pos;
        return;
    }

    if (drag == Drag::create)
    {
        if (isPositiveAndBelow (createdNote, (int) working.notes.size()))
        {
            auto& n = working.notes[(size_t) createdNote];
            const double step = grid > 0.0 ? grid : 0.25;
            const double end = std::ceil ((beatForX (pos.x) - 1.0e-6) / step) * step;
            n.length = jmax (step, end - n.start);
            repaint();
        }
        return;
    }

    if (drag != Drag::move && drag != Drag::resize)
        return;

    const double deltaBeats = (pos.x - dragStart.x) / pixelsPerBeat;
    const int deltaPitch = (int) std::lround ((dragStart.y - pos.y) / rowHeight);

    for (size_t i = 0; i < working.notes.size(); ++i)
    {
        if (! selected[i]) continue;
        auto& n = working.notes[i];
        const auto& o = dragOrigin[i];

        if (drag == Drag::move)
        {
            const double snapped = snap (dragBeatOffset + deltaBeats) - dragBeatOffset;
            n.start = jmax (0.0, o.start + (grid > 0.0 ? snapped : deltaBeats));
            n.pitch = snapPitch (jlimit (lowestPitch, highestPitch, o.pitch + deltaPitch));
        }
        else
        {
            const double minLength = grid > 0.0 ? grid : 1.0 / 32.0;
            double newEnd = o.end() + deltaBeats;
            if (grid > 0.0) newEnd = snap (newEnd);
            n.length = jmax (minLength, newEnd - o.start);
        }
    }

    dragChanged = (pos - dragStart).getDistanceFromOrigin() > 2.0f;
    repaint();
}

void PianoRoll::mouseUp (const MouseEvent&)
{
    const auto finished = drag;
    drag = Drag::none;

    if (finished == Drag::chordTone)
    {
        if (dragChanged)
        {
            commit (pb::tr ("cb.undo.chordTone"));
            processor.playNotes (1, working.chords[(size_t) jlimit (0, (int) working.chords.size() - 1, dragChord)].pitches(), 90, 0.5);
        }
        else
        {
            // nur geklickt: Akkord wählen; zurück auf den Stand vor dem Klick
            if (isPositiveAndBelow (dragChord, (int) working.chords.size()))
                toggleChord (dragChord);
        }
        dragChord = -1;
        repaint();
        return;
    }

    if (finished == Drag::erase)
    {
        if (! erasedRects.empty())
            commit (pb::tr ((int) erasedRects.size() == 1 ? "hb.undo.deleteNote" : "hb.undo.deleteNotes"));
        erasedRects.clear();
        repaint();
        return;
    }

    if (finished == Drag::create)
    {
        createdNote = -1;
        commit (pb::tr ("hb.undo.addNote"));
        repaint();
        return;
    }

    if ((finished == Drag::move || finished == Drag::resize) && dragChanged)
        commit (finished == Drag::move ? pb::tr ("hb.undo.moveNotes") : pb::tr ("hb.undo.resize"));
    else if (finished == Drag::move || finished == Drag::resize)
        working.notes = dragOrigin;

    if (finished == Drag::select && onSelectionChanged)
        onSelectionChanged();

    repaint();
}

void PianoRoll::eraseAlong (Point<float> from, Point<float> to)
{
    // die Strecke in kleinen Schritten abtasten, damit schnelle Züge keine Note überspringen
    const int steps = jmax (1, (int) std::ceil (from.getDistanceFrom (to) / 3.0f));
    bool changed = false;
    for (int k = 0; k <= steps; ++k)
    {
        const auto p = from + (to - from) * ((float) k / (float) steps);
        if (! rollArea().contains (p))
            continue;
        bool edge = false;
        const int hit = noteAt (p, edge);
        if (hit < 0)
            continue;
        erasedRects.push_back (noteBounds (working.notes[(size_t) hit]));
        working.notes.erase (working.notes.begin() + hit);
        selected.erase (selected.begin() + hit);
        changed = true;
    }
    if (changed)
        repaint();
}

void PianoRoll::mouseMove (const MouseEvent& e)
{
    if (mode == Mode::chords && stripArea().contains (e.position))
    {
        const int c = working.chords.empty() ? (generateHint().contains (e.position) ? -2 : -1) : chordAt (e.position);
        setMouseCursor (c != -1 ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
        if (c != hoverChord) { hoverChord = c; repaint(); }
        return;
    }
    if (hoverChord != -1) { hoverChord = -1; repaint(); }

    bool edge = false;
    const int hit = rollArea().contains (e.position) ? noteAt (e.position, edge) : -1;
    const bool overChord = hit < 0 && chordAt (e.position) >= 0;
    setMouseCursor (hit < 0 ? (overChord ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor)
                            : edge ? MouseCursor::LeftRightResizeCursor : MouseCursor::DraggingHandCursor);
    if (hit != hoverNote)
    {
        hoverNote = hit;
        repaint();
    }
}

void PianoRoll::mouseExit (const MouseEvent&)
{
    if (hoverNote >= 0 || hoverChord != -1)
    {
        hoverNote = -1;
        hoverChord = -1;
        repaint();
    }
}

void PianoRoll::mouseDoubleClick (const MouseEvent& e)
{
    if (! rollArea().contains (e.position))
        return;

    bool edge = false;
    const int hit = noteAt (e.position, edge);

    if (hit >= 0)
    {
        working.notes.erase (working.notes.begin() + hit);
        selected.erase (selected.begin() + hit);
        commit (pb::tr ("hb.undo.deleteNote"));
        return;
    }
}

void PianoRoll::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& wheel)
{
    const float delta = (std::abs (wheel.deltaY) > std::abs (wheel.deltaX) ? wheel.deltaY : -wheel.deltaX) * (wheel.isReversed ? -1.0f : 1.0f);

    if (e.mods.isCommandDown())
    {
        const double anchor = beatForX (e.position.x);
        pixelsPerBeat = jlimit (8.0, 400.0, pixelsPerBeat * (1.0 + delta * 0.6));
        scrollBeat = jmax (0.0, anchor - (e.position.x - (float) keyboardWidth) / pixelsPerBeat);
    }
    else if (e.mods.isAltDown())
        rowHeight = jlimit (7.0f, 28.0f, rowHeight * (1.0f + delta * 0.5f));
    else if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
        scrollBeat = jmax (0.0, scrollBeat - delta * 200.0 / pixelsPerBeat);
    else
        topPitch += delta * 10.0;

    clampView();
    updateScrollBars();
    repaint();
}

bool PianoRoll::keyPressed (const KeyPress& key)
{
    const auto mods = key.getModifiers();

    if (key == KeyPress::deleteKey || key == KeyPress::backspaceKey)
    {
        if (! hasSelection())
            return true;
        std::vector<hb::Note> kept;
        for (size_t i = 0; i < working.notes.size(); ++i)
            if (! selected[i]) kept.push_back (working.notes[i]);
        working.notes = kept;
        selected.assign (working.notes.size(), false);
        commit (pb::tr ("hb.undo.deleteNotes"));
        return true;
    }

    if (mods.isCommandDown() && key.getKeyCode() == 'A')
    {
        std::fill (selected.begin(), selected.end(), true);
        repaint();
        if (onSelectionChanged) onSelectionChanged();
        return true;
    }

    if (mods.isCommandDown() && key.getKeyCode() == 'Z')
    {
        mods.isShiftDown() ? processor.getUndoManager (track()).redo() : processor.getUndoManager (track()).undo();
        return true;
    }

    if (mods.isCommandDown() && key.getKeyCode() == 'Y')
    {
        processor.getUndoManager (track()).redo();
        return true;
    }

    if (key.getKeyCode() == KeyPress::upKey || key.getKeyCode() == KeyPress::downKey)
    {
        const int step = (key.getKeyCode() == KeyPress::upKey ? 1 : -1) * (mods.isShiftDown() ? 12 : 1);
        for (int i : getSelectedOrAll())
            working.notes[(size_t) i].pitch = jlimit (0, 127, working.notes[(size_t) i].pitch + step);
        commit (pb::tr ("hb.undo.transpose"));
        return true;
    }

    if (key == KeyPress::escapeKey)
    {
        std::fill (selected.begin(), selected.end(), false);
        selectedChords.clear();
        if (onChordSelectionChanged) onChordSelectionChanged();
        repaint();
        return true;
    }

    return false;
}
