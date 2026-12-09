#include "Controls.h"
#include "../Model/Scales.h"
#include "../Dsp/ChordEngine.h"

using namespace juce;

namespace cb
{
//==============================================================================
LookAndFeel::LookAndFeel()
{
    refreshColours();
}

void LookAndFeel::refreshColours()
{
    setColour (TextEditor::textColourId, colour::text);
    setColour (TextEditor::highlightColourId, colour::melodyNote.withAlpha (0.25f));
    setColour (TextEditor::highlightedTextColourId, colour::text);
    setColour (CaretComponent::caretColourId, colour::text);
    setColour (TooltipWindow::textColourId, Colours::white);
    setColour (ScrollBar::thumbColourId, colour::scrollThumb);
    setColour (AlertWindow::backgroundColourId, colour::card);
    setColour (AlertWindow::textColourId, colour::text);
    setColour (AlertWindow::outlineColourId, colour::cardBorder);
    setColour (TextButton::buttonColourId, colour::field);
    setColour (TextButton::textColourOffId, colour::text);
    setColour (ResizableWindow::backgroundColourId, colour::card);
    setColour (PopupMenu::backgroundColourId, colour::card);
    setColour (PopupMenu::textColourId, colour::text);
    setColour (PopupMenu::highlightedBackgroundColourId, colour::track);
    setColour (PopupMenu::highlightedTextColourId, colour::text);
    setColour (ListBox::backgroundColourId, colour::card);
    setColour (ListBox::textColourId, colour::text);
    setColour (Label::textColourId, colour::text);
    setColour (ComboBox::backgroundColourId, colour::field);
    setColour (ComboBox::textColourId, colour::text);
    setColour (TextEditor::backgroundColourId, colour::field);
}

Typeface::Ptr LookAndFeel::getTypefaceForFont (const Font& f)
{
    if (f.getTypefaceName() == Font::getDefaultSansSerifFontName() || f.getTypefaceName().isEmpty())
        return font (f.getHeight(), f.isBold() ? Weight::bold : Weight::semiBold).getTypefacePtr();
    return LookAndFeel_V4::getTypefaceForFont (f);
}

Rectangle<int> LookAndFeel::getTooltipBounds (const String& text, Point<int> screenPos, Rectangle<int> parentArea)
{
    TextLayout layout;
    AttributedString s;
    s.append (text, font (12.0f, Weight::semiBold), Colours::white);
    s.setWordWrap (AttributedString::byWord);
    layout.createLayout (s, 280.0f);
    const int w = (int) std::ceil (layout.getWidth()) + 20, h = (int) std::ceil (layout.getHeight()) + 14;
    return Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 16,
                           screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 8) : screenPos.y + 14, w, h)
        .constrainedWithin (parentArea);
}

void LookAndFeel::drawTooltip (Graphics& g, const String& text, int width, int height)
{
    const auto r = Rectangle<float> ((float) width, (float) height);
    g.setColour (theme::pick (colour::ink, Colour (0xff3a3d42)));
    g.fillRoundedRectangle (r, 7.0f);
    AttributedString s;
    s.append (text, font (12.0f, Weight::semiBold), Colours::white);
    s.setWordWrap (AttributedString::byWord);
    TextLayout layout;
    layout.createLayout (s, (float) width - 20.0f);
    layout.draw (g, r.reduced (10.0f, 7.0f));
}

void LookAndFeel::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int width, int height, bool vertical,
                                 int thumbStart, int thumbSize, bool over, bool)
{
    if (thumbSize <= 0)
        return;
    auto r = vertical ? Rectangle<float> ((float) x + 3.0f, (float) thumbStart, (float) width - 6.0f, (float) thumbSize)
                      : Rectangle<float> ((float) thumbStart, (float) y + 3.0f, (float) thumbSize, (float) height - 6.0f);
    g.setColour (colour::scrollThumb.withAlpha (over ? 0.95f : 0.7f));
    g.fillRoundedRectangle (r, jmin (r.getWidth(), r.getHeight()) * 0.5f);
}

//==============================================================================
Clickable::Clickable()
{
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void Clickable::mouseEnter (const MouseEvent&) { hover = true; repaint(); }
void Clickable::mouseExit (const MouseEvent&)  { hover = false; repaint(); }
void Clickable::mouseDown (const MouseEvent&)  { down = true; repaint(); }

void Clickable::mouseUp (const MouseEvent& e)
{
    const bool wasDown = down;
    down = false;
    repaint();
    if (wasDown && isEnabled() && getLocalBounds().contains (e.getPosition()) && onClick)
        onClick();
}

//==============================================================================
void Button::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const auto& st = cb::style (animal);
    const float alpha = isEnabled() ? 1.0f : 0.4f;
    Colour textColour = colour::keyText;

    switch (style)
    {
        case Style::key:
            if (latched)
            {
                g.setColour (st.soft);
                g.fillRoundedRectangle (r, 8.0f);
                g.setColour (st.soft.darker (0.08f));
                g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
            }
            else
                drawKey (g, r, hover && isEnabled(), down);
            break;
        case Style::ink:
            g.setColour (st.ink.brighter (hover ? 0.12f : 0.0f).withMultipliedAlpha (alpha));
            g.fillRoundedRectangle (down ? r.reduced (r.getWidth() * 0.01f) : r, 8.0f);
            textColour = Colours::white;
            break;
        case Style::record:
            g.setColour (colour::record.brighter (hover ? 0.08f : 0.0f));
            g.fillRoundedRectangle (down ? r.reduced (r.getWidth() * 0.01f) : r, 8.0f);
            textColour = Colours::white;
            break;
        case Style::ghost:
            if (hover && isEnabled())
            {
                g.setColour (colour::keyHover);
                g.fillRoundedRectangle (r, 8.0f);
            }
            textColour = colour::muted;
            break;
        case Style::soft:
            g.setColour (latched ? st.soft : colour::field);
            g.fillRoundedRectangle (r, 8.0f);
            break;
    }

    const auto label = getText();
    const auto f = font (fontSize, Weight::bold);
    const float textW = label.isNotEmpty() ? GlyphArrangement::getStringWidth (f, label) : 0.0f;
    const float iconW = hasIcon ? iconSize : (style == Style::record ? 10.0f : 0.0f);
    const float extra = extraWidth;
    const float gap = (iconW > 0.0f || extra > 0.0f) && textW > 0.0f ? 7.0f : 0.0f;
    const float total = extra + iconW + gap + textW;
    float x = r.getCentreX() - total * 0.5f;

    g.setOpacity (1.0f);
    if (extra > 0.0f && drawExtra)
    {
        drawExtra (g, Rectangle<float> (x, r.getY(), extra, r.getHeight()));
        x += extra;
    }

    if (style == Style::record && ! hasIcon)
    {
        g.setColour (Colours::white);
        g.fillEllipse (Rectangle<float> (10.0f, 10.0f).withCentre ({ x + 5.0f, r.getCentreY() }));
        x += 10.0f;
    }
    else if (hasIcon)
    {
        const auto ir = Rectangle<float> (iconSize, iconSize).withCentre ({ x + iconSize * 0.5f, r.getCentreY() });
        Graphics::ScopedSaveState save (g);
        if (iconRotation != 0.0f)
            g.addTransform (AffineTransform::rotation (iconRotation, ir.getCentreX(), ir.getCentreY()));
        drawIcon (g, icon, ir, (style == Style::ink || style == Style::record ? Colours::white : theme::live (iconColour)).withMultipliedAlpha (alpha));
        x += iconSize;
    }
    x += gap;

    if (label.isNotEmpty())
    {
        g.setColour (textColour.withMultipliedAlpha (alpha));
        g.setFont (f);
        g.drawText (label, Rectangle<float> (x, r.getY(), textW + 2.0f, r.getHeight()), Justification::centredLeft, false);
    }

    if (overlay)
        overlay (g, getLocalBounds().toFloat());
}

//==============================================================================
Toggle::Toggle (const String& key, bool isSmall) : labelKey (key), small (isSmall) {}

void Toggle::setValue (bool v, bool notify)
{
    if (value == v)
        return;
    value = v;
    repaint();
    if (notify)
    {
        if (attachment != nullptr)
            attachment->setValueAsCompleteGesture (v ? 1.0f : 0.0f);
        if (onChange)
            onChange (v);
    }
}

void Toggle::attach (RangedAudioParameter& p)
{
    attachment = std::make_unique<ParameterAttachment> (p, [this] (float v) { value = v > 0.5f; repaint(); });
    attachment->sendInitialUpdate();
}

void Toggle::mouseUp (const MouseEvent& e)
{
    const bool wasDown = down;
    down = false;
    if (wasDown && isEnabled() && getLocalBounds().contains (e.getPosition()))
        setValue (! value, true);
    repaint();
}

void Toggle::paint (Graphics& g)
{
    const float w = small ? 38.0f : 42.0f, h = small ? 22.0f : 24.0f;
    const auto track = Rectangle<float> (0.0f, ((float) getHeight() - h) * 0.5f, w, h);
    Graphics::ScopedSaveState save (g);
    if (! isEnabled())
        g.setOpacity (0.45f);
    drawToggle (g, track, value, cb::style (animal).ink);
    if (labelKey.isNotEmpty())
    {
        g.setColour (colour::text.withMultipliedAlpha (isEnabled() ? 1.0f : 0.45f));
        g.setFont (font (13.0f, Weight::bold));
        g.drawText (pb::tr (labelKey), getLocalBounds().toFloat().withTrimmedLeft (w + 10.0f), Justification::centredLeft, false);
    }
}

//==============================================================================
Segmented::Segmented (StringArray textKeys) : keys (std::move (textKeys)) {}

void Segmented::setSelected (int index, bool notify)
{
    index = jlimit (0, jmax (0, keys.size() - 1), index);
    if (selected == index && ! notify)
        return;
    selected = index;
    repaint();
    if (notify)
    {
        if (attachment != nullptr)
            attachment->setValueAsCompleteGesture ((float) index);
        if (onChange)
            onChange (index);
    }
}

void Segmented::attach (RangedAudioParameter& p)
{
    attachment = std::make_unique<ParameterAttachment> (p, [this] (float v) { selected = roundToInt (v); repaint(); });
    attachment->sendInitialUpdate();
}

Rectangle<float> Segmented::segment (int i) const
{
    auto inner = getLocalBounds().toFloat().reduced (padding);
    const int n = jmax (1, keys.size());
    const float gap = 4.0f;
    if ((int) widths.size() == n)
    {
        float x = inner.getX();
        for (int k = 0; k < i; ++k)
            x += widths[(size_t) k] + gap;
        return { x, inner.getY(), widths[(size_t) i], inner.getHeight() };
    }
    const float w = (inner.getWidth() - gap * (float) (n - 1)) / (float) n;
    return { inner.getX() + (w + gap) * (float) i, inner.getY(), w, inner.getHeight() };
}

int Segmented::segmentAt (Point<float> p) const
{
    for (int i = 0; i < keys.size(); ++i)
        if (segment (i).expanded (2.0f, 4.0f).contains (p))
            return i;
    return -1;
}

void Segmented::mouseUp (const MouseEvent& e)
{
    down = false;
    const int i = segmentAt (e.position);
    if (i >= 0 && isEnabled())
        setSelected (i, true);
}

void Segmented::mouseMove (const MouseEvent& e)
{
    const int h = segmentAt (e.position);
    if (h != hoverIndex) { hoverIndex = h; repaint(); }
}

void Segmented::paint (Graphics& g)
{
    const auto& st = cb::style (animal);
    g.setColour (colour::track);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), trackRadius);

    for (int i = 0; i < keys.size(); ++i)
    {
        const auto r = segment (i);
        const bool active = i == selected;
        if (active)
        {
            g.setColour (st.ink);
            g.fillRoundedRectangle (r, jmax (4.0f, trackRadius - 2.0f));
        }
        else if (i == hoverIndex && isMouseOver())
        {
            g.setColour (colour::card.withAlpha (0.6f));
            g.fillRoundedRectangle (r, jmax (4.0f, trackRadius - 2.0f));
        }

        const auto text = pb::tr (keys[i]);
        const auto f = font (textSize, Weight::bold);
        const float tw = GlyphArrangement::getStringWidth (f, text);
        const bool dot = i < (int) dots.size();
        float x = r.getCentreX() - (tw + (dot ? 13.0f : 0.0f)) * 0.5f;
        if (dot)
        {
            const auto c = dots[(size_t) i];
            drawLed (g, { x + 3.5f, r.getCentreY() }, 7.0f, c, c == colour::live);
            x += 13.0f;
        }
        g.setColour (active ? Colours::white : colour::muted);
        g.setFont (f);
        g.drawText (text, Rectangle<float> (x, r.getY(), tw + 2.0f, r.getHeight()), Justification::centredLeft, false);
    }
}

//==============================================================================
Knob::Knob (const String& key) : Slider (RotaryHorizontalVerticalDrag, NoTextBox), titleKey (key)
{
    setRotaryParameters (degreesToRadians (-135.0f), degreesToRadians (135.0f), true);
    setMouseDragSensitivity (180);
    setVelocityBasedMode (false);
    setMouseCursor (MouseCursor::UpDownResizeCursor);
}

void Knob::attach (AudioProcessorValueTreeState& state, const String& paramId)
{
    attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (state, paramId, *this);
    if (auto* p = state.getParameter (paramId))
        setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void Knob::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    g.setColour (colour::text);
    g.setFont (font (12.0f, Weight::bold));
    g.drawText (pb::tr (titleKey), b.withHeight (16.0f), Justification::centred, false);

    const auto dial = Rectangle<float> (52.0f, 52.0f).withCentre ({ b.getCentreX(), 22.0f + 26.0f });
    const float a0 = degreesToRadians (-135.0f), a1 = degreesToRadians (135.0f);
    const float t = (float) valueToProportionOfLength (getValue());
    const float av = a0 + (a1 - a0) * t;

    Path track, value;
    const float ring = 6.0f;
    track.addPieSegment (dial, a0, a1, (dial.getWidth() - 2.0f * ring) / dial.getWidth());
    g.setColour (colour::cardBorder);
    g.fillPath (track);
    if (t > 0.001f)
    {
        value.addPieSegment (dial, a0, av, (dial.getWidth() - 2.0f * ring) / dial.getWidth());
        g.setColour (cb::style (animal).accent);
        g.fillPath (value);
    }

    const auto cap = dial.reduced (ring);
    g.setColour (colour::shadow.withAlpha (0.12f));
    g.fillEllipse (cap.translated (0.0f, 1.0f).expanded (0.8f));
    g.setColour (theme::pick (Colours::white, Colour (0xff3a3d42)));
    g.fillEllipse (cap);

    Path pointer;
    pointer.addRoundedRectangle (-1.0f, -cap.getHeight() * 0.5f + 3.0f, 2.0f, 12.0f, 1.0f);
    g.setColour (theme::pick (Colour (0xff2a2d33), Colour (0xffe6e8eb)));
    g.fillPath (pointer, AffineTransform::rotation (av).translated (cap.getCentreX(), cap.getCentreY()));

    g.setColour (colour::text);
    g.setFont (numberFont (13.0f, Weight::bold));
    const auto text = format ? format (getValue()) : String (getValue(), 1);
    g.drawText (text, Rectangle<float> (b.getX(), dial.getBottom() + 4.0f, b.getWidth(), 18.0f), Justification::centred, false);
}

//==============================================================================
Stepper::Stepper()
{
    for (auto* b : { &minus, &plus })
    {
        b->setStyle (Button::Style::ghost);
        b->setIcon (b == &minus ? Icon::minus : Icon::plus, colour::muted, 14.0f);
        addAndMakeVisible (*b);
    }
    minus.onClick = [this] { if (onStep) onStep (-1); };
    plus.onClick = [this] { if (onStep) onStep (1); };
}

void Stepper::attach (RangedAudioParameter& p, int lo, int hi, std::function<String (int)> format)
{
    attachment = std::make_unique<ParameterAttachment> (p, [this, format] (float v) { setText (format (roundToInt (v))); });
    auto* a = attachment.get();
    onStep = [a, &p, lo, hi] (int delta)
    {
        const int current = roundToInt (p.convertFrom0to1 (p.getValue()));
        a->setValueAsCompleteGesture ((float) jlimit (lo, hi, current + delta));
    };
    attachment->sendInitialUpdate();
}

void Stepper::resized()
{
    auto b = getLocalBounds();
    const int h = jmin (30, b.getHeight());
    minus.setBounds (b.removeFromLeft (30).withSizeKeepingCentre (30, h));
    plus.setBounds (b.removeFromRight (30).withSizeKeepingCentre (30, h));
}

void Stepper::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const float h = jmin (30.0f, b.getHeight());
    const auto well = Rectangle<float> (jmin (valueWidth, b.getWidth() - 68.0f), h).withCentre (b.getCentre());
    g.setColour (colour::field);
    g.fillRoundedRectangle (well, 7.0f);
    g.setColour (colour::text);
    g.setFont (numberFont (13.0f, Weight::bold));
    g.drawText (value, well, Justification::centred, false);
}

//==============================================================================
void Field::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (0.5f);
    const auto& st = cb::style (animal);
    if (style == Style::outlined)
    {
        g.setColour (colour::card);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (open ? st.ink : hover ? colour::keyHoverBorder : colour::keyBorder);
        g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
    }
    else
    {
        g.setColour (hover ? colour::track : colour::field);
        g.fillRoundedRectangle (r, 8.0f);
    }

    auto inner = r.reduced (style == Style::outlined ? 10.0f : 12.0f, 0.0f);
    drawChevron (g, inner.removeFromRight (12.0f), colour::muted, open ? MathConstants<float>::pi : 0.0f);
    if (hasDot)
    {
        g.setColour (dot);
        g.fillEllipse (Rectangle<float> (7.0f, 7.0f).withCentre ({ inner.getX() + 3.5f, inner.getCentreY() }));
        inner.removeFromLeft (13.0f);
    }
    if (labelKey.isNotEmpty())
    {
        const auto f = font (11.0f, Weight::semiBold);
        const auto label = pb::tr (labelKey);
        const float w = GlyphArrangement::getStringWidth (f, label);
        g.setColour (colour::muted);   // #6B7280 auf #F4F5F7 läge unter 4,5:1
        g.setFont (f);
        g.drawText (label, inner.removeFromLeft (w + 2.0f), Justification::centredLeft, false);
        inner.removeFromLeft (6.0f);
    }
    g.setColour (colour::text.withMultipliedAlpha (isEnabled() ? 1.0f : 0.45f));
    g.setFont (font (style == Style::outlined ? 13.0f : 12.5f, Weight::bold));
    g.drawText (value, inner.withTrimmedRight (4.0f), Justification::centredLeft, true);
}

//==============================================================================
PopoverLayer::PopoverLayer()
{
    setInterceptsMouseClicks (false, true);
    setWantsKeyboardFocus (true);
}

PopoverLayer* PopoverLayer::find (Component& c)
{
    for (auto* p = &c; p != nullptr; p = p->getParentComponent())
        if (auto* root = dynamic_cast<PopoverRoot*> (p))
            return &root->popoverLayer();
    return nullptr;
}

void PopoverLayer::show (std::unique_ptr<Component> content, Rectangle<int> anchor, bool below, bool alignRight, int gap,
                         std::function<void()> onClose)
{
    close();
    beforeClose = nullptr;
    current = std::move (content);
    closeCallback = std::move (onClose);
    const int m = PopoverPanel::shadowMargin;
    const bool panel = dynamic_cast<PopoverPanel*> (current.get()) != nullptr;
    const int inset = panel ? m : 0;
    const int w = current->getWidth(), h = current->getHeight();
    int x = alignRight ? anchor.getRight() - w + inset : anchor.getX() - inset;
    int y = below ? anchor.getBottom() + gap - inset : anchor.getY() - gap - h + inset;
    x = jlimit (-inset + 4, getWidth() - w + inset - 4, x);
    y = jlimit (-inset + 4, getHeight() - h + inset - 4, y);
    current->setTopLeftPosition (x, y);
    addAndMakeVisible (*current);
    setInterceptsMouseClicks (true, true);
    toFront (false);
    grabKeyboardFocus();
}

void PopoverLayer::close()
{
    if (current == nullptr)
        return;
    if (auto before = std::move (beforeClose))
    {
        beforeClose = nullptr;
        before();
    }
    auto old = std::move (current);
    removeChildComponent (old.get());
    setInterceptsMouseClicks (false, true);
    auto cb = std::move (closeCallback);
    closeCallback = nullptr;
    old.reset();
    if (cb)
        cb();
}

void PopoverLayer::mouseDown (const MouseEvent& e)
{
    // Klick daneben: schließen (der Klick selbst geht nicht durch, wie bei einem Menü)
    if (current != nullptr && e.eventComponent == this)
        close();
}

bool PopoverLayer::keyPressed (const KeyPress& key)
{
    if (key == KeyPress::escapeKey && current != nullptr)
    {
        close();
        return true;
    }
    return false;
}

void PopoverLayer::paint (Graphics&) {}

//==============================================================================
namespace
{
    constexpr int whiteRoots[7] = { 0, 2, 4, 5, 7, 9, 11 };
    constexpr int blackRoots[5][2] = { { 1, 0 }, { 3, 1 }, { 6, 3 }, { 8, 4 }, { 10, 5 } };
}

RootPiano::RootPiano (Animal a, int sel, int root, int scale, bool isLarge)
    : animal (a), selected (sel), keyRoot (root), keyScale (scale), large (isLarge)
{
    const float kw = large ? 36.0f : 38.0f;
    setSize ((int) (kw * 7.0f), large ? 96 : 74);
    setMouseCursor (MouseCursor::PointingHandCursor);
}

Rectangle<float> RootPiano::whiteKey (int i) const
{
    const float kw = large ? 36.0f : 38.0f;
    return { (float) i * kw, 0.0f, kw - 2.0f, (float) getHeight() };
}

Rectangle<float> RootPiano::blackKey (int i) const
{
    const float kw = large ? 36.0f : 38.0f;
    return { (float) blackRoots[i][1] * kw + kw - 12.0f, 0.0f, 22.0f, large ? 58.0f : 44.0f };
}

int RootPiano::keyAt (Point<float> p) const
{
    for (int i = 0; i < 5; ++i)
        if (blackKey (i).contains (p)) return blackRoots[i][0];
    for (int i = 0; i < 7; ++i)
        if (whiteKey (i).contains (p)) return whiteRoots[i];
    return -1;
}

void RootPiano::mouseMove (const MouseEvent& e)
{
    const int k = keyAt (e.position);
    if (k != hoverKey) { hoverKey = k; repaint(); }
}

void RootPiano::mouseUp (const MouseEvent& e)
{
    const int k = keyAt (e.position);
    if (k < 0 || (keyOnly && ! hb::scales::contains (k, keyRoot, keyScale)))
        return;
    if (onPick)
        onPick (k);
}

void RootPiano::paint (Graphics& g)
{
    const auto& st = cb::style (animal);
    const bool bee = animal == Animal::bee;
    const Colour selFill = bee ? colour::selectedBee : colour::selectedSoft;
    const Colour selEdge = st.accent;

    for (int i = 0; i < 7; ++i)
    {
        const int r = whiteRoots[i];
        const auto k = whiteKey (i);
        const bool sel = r == selected, inKey = hb::scales::contains (r, keyRoot, keyScale);
        const bool off = keyOnly && ! inKey;
        Graphics::ScopedSaveState save (g);
        if (off) g.setOpacity (0.35f);
        Path p;
        p.addRoundedRectangle (k.getX(), k.getY(), k.getWidth(), k.getHeight(), 8.0f, 8.0f, false, false, true, true);
        g.setColour (sel ? selFill : r == hoverKey && ! off ? colour::keyHover : colour::card);
        g.fillPath (p);
        g.setColour (sel && large ? selEdge : colour::keyBorder);
        g.strokePath (p, PathStrokeType (1.0f));
        if (inKey && (! large || r != keyRoot))
        {
            g.setColour (st.accent);
            g.fillEllipse (Rectangle<float> (5.0f, 5.0f).withCentre ({ k.getCentreX(), k.getBottom() - (large ? 24.5f : 22.5f) }));
        }
        g.setColour (colour::text);
        g.setFont (font (11.0f, Weight::bold));
        g.drawText (pitchClassName (r), k.withTrimmedBottom (5.0f).removeFromBottom (14.0f), Justification::centred, false);
    }

    for (int i = 0; i < 5; ++i)
    {
        const int r = blackRoots[i][0];
        const auto k = blackKey (i);
        const bool sel = r == selected, inKey = hb::scales::contains (r, keyRoot, keyScale);
        const bool off = keyOnly && ! inKey;
        Graphics::ScopedSaveState save (g);
        if (off) g.setOpacity (0.35f);
        Path p;
        p.addRoundedRectangle (k.getX(), k.getY(), k.getWidth(), k.getHeight(), 5.0f, 5.0f, false, false, true, true);
        g.setColour (sel ? (bee && ! large ? colour::chordNote : st.accent) : colour::blackKey.brighter (r == hoverKey && ! off ? 0.25f : 0.0f));
        g.fillPath (p);
        if (inKey && ! sel && large)
        {
            g.setColour (st.accent);
            g.fillRect (k.withTop (k.getBottom() - 3.0f).reduced (2.0f, 0.0f));
        }
        g.setColour (sel ? Colour (0xff16181b) : inKey || ! large ? Colours::white : colour::blackKeyOff);   // auf Akzent immer dunkle Tinte
        g.setFont (font (9.0f, Weight::bold));
        g.drawText (pitchClassName (r), k.withTrimmedBottom (4.0f).removeFromBottom (12.0f), Justification::centred, false);
    }
}

//==============================================================================
namespace
{
    /** Popover mit einer Komponente darin (Padding 10). */
    class WrapPopover : public PopoverPanel
    {
    public:
        explicit WrapPopover (std::unique_ptr<Component> c) : inner (std::move (c))
        {
            addAndMakeVisible (*inner);
            setSize (inner->getWidth() + 2 * (shadowMargin + 10), inner->getHeight() + 2 * (shadowMargin + 10));
            inner->setTopLeftPosition (shadowMargin + 10, shadowMargin + 10);
        }
        std::unique_ptr<Component> inner;
    };

    Animal animalOf (Component& c)
    {
        if (auto* cl = dynamic_cast<Clickable*> (&c))
            return cl->getAnimal();
        return Animal::hummingbird;
    }
}

RootPicker::RootPicker() : Field (Style::outlined) { setTooltipKey ("cb.key.root"); }

void RootPicker::attach (AudioProcessorValueTreeState& s)
{
    state = &s;
    rootAttachment = std::make_unique<ParameterAttachment> (*s.getParameter ("root"), [this] (float) { refresh(); });
    scaleAttachment = std::make_unique<ParameterAttachment> (*s.getParameter ("scale"), [this] (float) { repaint(); });
    refresh();
}

void RootPicker::refresh()
{
    if (state != nullptr)
        setText (pitchClassName ((int) state->getRawParameterValue ("root")->load()));
}

void RootPicker::mouseUp (const MouseEvent& e)
{
    Clickable::mouseUp (e);
    if (state == nullptr || ! getLocalBounds().contains (e.getPosition()))
        return;
    auto* layer = PopoverLayer::find (*this);
    if (layer == nullptr)
        return;

    const int root = (int) state->getRawParameterValue ("root")->load();
    const int scale = (int) state->getRawParameterValue ("scale")->load();
    auto piano = std::make_unique<RootPiano> (animalOf (*this), root, root, scale, true);
    auto* rootParam = state->getParameter ("root");
    piano->onPick = [rootParam, layer] (int r)
    {
        rootParam->beginChangeGesture();
        rootParam->setValueNotifyingHost (rootParam->convertTo0to1 ((float) r));
        rootParam->endChangeGesture();
        MessageManager::callAsync ([layer] { layer->close(); });
    };
    setOpen (true);
    layer->show (std::make_unique<WrapPopover> (std::move (piano)), layer->getLocalArea (this, getLocalBounds()), false, false, 8,
                 [safe = SafePointer<RootPicker> (this)] { if (safe != nullptr) safe->setOpen (false); });
}

ScalePicker::ScalePicker() : Field (Style::outlined) { setTooltipKey ("cb.key.scale"); }

void ScalePicker::attach (AudioProcessorValueTreeState& s)
{
    state = &s;
    attachment = std::make_unique<ParameterAttachment> (*s.getParameter ("scale"), [this] (float v) { setText (scaleName (roundToInt (v))); });
    attachment->sendInitialUpdate();
}

void ScalePicker::mouseUp (const MouseEvent& e)
{
    Clickable::mouseUp (e);
    if (state == nullptr || ! getLocalBounds().contains (e.getPosition()))
        return;
    auto* layer = PopoverLayer::find (*this);
    if (layer == nullptr)
        return;

    StringArray items;
    int selectedRow = 0;
    const int current = (int) state->getRawParameterValue ("scale")->load();
    for (int i = 0; i < hb::scales::numTypes; ++i)
    {
        items.add (scaleName (hb::scales::displayOrder()[i]));
        if (hb::scales::displayOrder()[i] == current)
            selectedRow = i;
    }

    auto* a = attachment.get();
    auto list = std::make_unique<ListPopover> (animalOf (*this), items, selectedRow, getWidth() + 20, [a, layer] (int row)
    {
        a->setValueAsCompleteGesture ((float) hb::scales::displayOrder()[row]);
        MessageManager::callAsync ([layer] { layer->close(); });
    });
    setOpen (true);
    layer->show (std::move (list), layer->getLocalArea (this, getLocalBounds()), false, false, 8,
                 [safe = SafePointer<ScalePicker> (this)] { if (safe != nullptr) safe->setOpen (false); });
}

//==============================================================================
ListPopover::ListPopover (Animal a, StringArray list, int sel, int width, std::function<void (int)> onPick)
    : animal (a), items (std::move (list)), selected (sel), pick (std::move (onPick))
{
    setSize (width + 2 * shadowMargin, items.size() * 31 + 12 + 2 * shadowMargin);
    setMouseCursor (MouseCursor::PointingHandCursor);
}

int ListPopover::rowAt (Point<float> p) const
{
    const auto area = panelArea().reduced (6.0f);
    if (! area.contains (p))
        return -1;
    return jlimit (0, items.size() - 1, (int) ((p.y - area.getY()) / 31.0f));
}

void ListPopover::mouseMove (const MouseEvent& e)
{
    const int r = rowAt (e.position);
    if (r != hoverRow) { hoverRow = r; repaint(); }
}

void ListPopover::mouseUp (const MouseEvent& e)
{
    const int r = rowAt (e.position);
    if (r >= 0 && pick)
        pick (r);
}

void ListPopover::paint (Graphics& g)
{
    PopoverPanel::paint (g);
    const auto area = panelArea().reduced (6.0f);
    const auto& st = cb::style (animal);
    for (int i = 0; i < items.size(); ++i)
    {
        auto row = Rectangle<float> (area.getX(), area.getY() + 31.0f * (float) i, area.getWidth(), 30.0f);
        if (i == selected || i == hoverRow)
        {
            g.setColour (i == selected ? st.soft : colour::keyHover);
            g.fillRoundedRectangle (row, 7.0f);
        }
        row = row.reduced (10.0f, 0.0f);
        if (i == selected)
            drawIcon (g, Icon::check, row.removeFromRight (14.0f).withSizeKeepingCentre (14.0f, 14.0f), st.ink, 2.4f);
        g.setColour (colour::text);
        g.setFont (font (13.0f, i == selected ? Weight::bold : Weight::semiBold));
        g.drawText (items[i], row, Justification::centredLeft, true);
    }
}

//==============================================================================
String scaleName (int scale)
{
    return pb::tr (hb::scales::typeNames()[jlimit (0, hb::scales::numTypes - 1, scale)]);
}

String keyName (int root, int scale)
{
    const bool german = pb::i18n::current() == pb::Language::german;
    const bool joined = german && (scale == hb::scales::major || scale == hb::scales::minor);
    return pitchClassName (root) + (joined ? "-" : " ") + scaleName (scale);
}

String chordName (int rootPc, int type)
{
    if (rootPc < 0)
        return {};
    static const char* suffixes[12] = { "", "m", "\xc2\xb0", "+", "7", "maj7", "m7", "m7\xe2\x99\xad" "5", "\xc2\xb0" "7", "sus2", "sus4", "5" };
    const String suffix = type >= 0 && type < 12 ? String::fromUTF8 (suffixes[type])
                                                : String (hb::chords::qualitySuffixes()[jlimit (0, hb::chords::numQualities - 1, type)]);
    return pitchClassName (rootPc) + suffix;
}

String chordTypeLabel (int type)
{
    static const char* keys[12] = { "cb.chordType.0", "cb.chordType.1", "cb.chordType.2", "cb.chordType.3", "cb.chordType.4", "cb.chordType.5",
                                    "cb.chordType.6", "cb.chordType.7", "cb.chordType.8", "cb.chordType.9", "cb.chordType.10", "cb.chordType.11" };
    return pb::tr (keys[jlimit (0, 11, type)]);
}
}
