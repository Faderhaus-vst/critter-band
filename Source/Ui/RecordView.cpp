#include "RecordView.h"
#include "../Dsp/Yin.h"

using namespace juce;

namespace cb
{
//==============================================================================
DawButton::DawButton (HummingbirdProcessor& p) : Button ("cb.rec.daw"), processor (p)
{
    setTooltipKey ("cb.rec.daw.tip");
}

hb::sequence::Channels DawButton::channels (HummingbirdProcessor& p)
{
    auto ch = [&p] (const char* id) { return (int) std::lround (p.params.getRawParameterValue (id)->load()); };
    return { ch ("melodyChannel"), ch ("chordChannel"), ch ("drumChannel") };
}

File DawButton::writeTempFile (HummingbirdProcessor& p, int animal)
{
    const auto dir = File::getSpecialLocation (File::tempDirectory).getChildFile ("Hummingbird");
    dir.createDirectory();
    for (const auto& f : dir.findChildFiles (File::findFiles, false, "*.mid"))
        if (f.getLastModificationTime() < Time::getCurrentTime() - RelativeTime::days (1))
            f.deleteFile();

    const auto file = dir.getChildFile ("Critter Band " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".mid");
    hb::sequence::writeMidiFile (p.getSequence (animal), file, channels (p));   // nur die Spur dieses Tiers
    return file;
}

void DawButton::mouseDrag (const MouseEvent& e)
{
    const auto& seq = processor.getSequence ((int) animal);
    if (dragging || e.getDistanceFromDragStart() < 6 || (seq.notes.empty() && seq.drums.empty()))
        return;

    dragging = true;
    down = false;
    repaint();
    const auto file = writeTempFile (processor, (int) animal);
    lastDragFile = file;
    lastDragAnimal = (int) animal;
    DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                          [safe = SafePointer<DawButton> (this)]
                                                          {
                                                              if (safe != nullptr)
                                                                  safe->dragging = false;
                                                          });
}

void DawButton::mouseUp (const MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() >= 6)
    {
        down = false;
        repaint();
        return;
    }
    Button::mouseUp (e);
}

//==============================================================================
String TempoButton::format (double bpm)
{
    return signedText (bpm, std::abs (bpm - std::round (bpm)) > 0.01 ? 1 : 0, false);
}

void TempoButton::setValue (double bpm, bool fromHost)
{
    if (std::abs (bpm - value) < 1.0e-6 && host == fromHost)
        return;
    value = bpm;
    host = fromHost;
    setTooltipKey (fromHost ? "cb.rec.bpm.host" : "cb.rec.bpm.tip");
    repaint();
}

void TempoButton::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const auto& st = style (animal);
    g.setColour (open ? st.soft : hover ? colour::track : colour::field);
    g.fillRoundedRectangle (r, 8.0f);
    if (open)
    {
        g.setColour (st.ink);
        g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
    }
    r = r.reduced (12.0f, 0.0f);
    drawChevron (g, r.removeFromRight (12.0f), colour::muted, open ? MathConstants<float>::pi : 0.0f);
    r.removeFromRight (6.0f);
    const auto unit = font (11.0f, Weight::semiBold);
    const float unitW = GlyphArrangement::getStringWidth (unit, "BPM") + 2.0f;
    g.setColour (colour::muted);
    g.setFont (unit);
    g.drawText ("BPM", r.removeFromRight (unitW), Justification::centredRight, false);
    r.removeFromRight (4.0f);
    g.setColour (host ? colour::muted : colour::text);
    g.setFont (numberFont (13.0f, Weight::bold));
    g.drawText (format (value), r, Justification::centredRight, false);
}

//==============================================================================
TempoPopover::TempoPopover (HummingbirdProcessor& p, Animal a, std::function<void (double)> applyFn)
    : processor (p), apply (std::move (applyFn))
{
    editor.setColour (TextEditor::textColourId, colour::text);
    editor.setColour (TextEditor::backgroundColourId, Colours::transparentBlack);
    editor.setColour (TextEditor::outlineColourId, Colours::transparentBlack);
    editor.setColour (TextEditor::focusedOutlineColourId, Colours::transparentBlack);
    editor.setColour (TextEditor::highlightColourId, style (a).soft.darker (0.05f));
    editor.setJustification (Justification::centred);
    editor.setFont (numberFont (18.0f, Weight::bold));
    editor.setInputRestrictions (6, "0123456789.,");
    editor.setIndents (0, 0);
    editor.setBorder ({});
    editor.setSelectAllWhenFocused (true);
    editor.addListener (this);
    editor.onTextChange = [this] { typed = true; repaint(); };
    editor.onKey = [this] (const KeyPress& k)
    {
        if (k.getKeyCode() == KeyPress::upKey)   { step (1.0);  return true; }
        if (k.getKeyCode() == KeyPress::downKey) { step (-1.0); return true; }
        return false;
    };
    editor.setTooltip (pb::tr ("cb.rec.bpm.tip"));
    addAndMakeVisible (editor);

    minus.setText (String::fromUTF8 ("\xe2\x88\x92"));
    plus.setText ("+");
    for (auto* b : { &minus, &plus, &tap })
    {
        b->setAnimal (a);
        b->setFontSize (b == &tap ? 12.5f : 16.0f);
        addAndMakeVisible (*b);
    }
    minus.setTooltipKey ("cb.rec.bpmDown");
    plus.setTooltipKey ("cb.rec.bpmUp");
    tap.setTooltipKey ("cb.rec.tap.tip");
    minus.onClick = [this] { step (-1.0); };
    plus.onClick = [this] { step (1.0); };
    tap.onClick = [this]
    {
        if (const auto v = tapTempo.tap (Time::getMillisecondCounterHiRes() / 1000.0))
        {
            apply (std::round (*v));
            showValue();
        }
        editor.grabKeyboardFocus();
    };

    const bool host = processor.hasHostTempo();
    for (Component* c : std::initializer_list<Component*> { &editor, &minus, &plus, &tap })
        c->setEnabled (! host);

    setWantsKeyboardFocus (true);
    setSize (220 + 2 * shadowMargin, 10 + 18 + 8 + 40 + 8 + 34 + 10 + 2 * shadowMargin);
    showValue();
    startTimerHz (10);
}

TempoPopover::~TempoPopover()
{
    editor.removeListener (this);
}

void TempoPopover::parentHierarchyChanged()
{
    // geöffnet: gleich tippen können, der Wert ist markiert
    if (isShowing() && editor.isEnabled())
        MessageManager::callAsync ([safe = SafePointer<TempoPopover> (this)]
        {
            if (safe != nullptr && safe->isShowing())
            {
                safe->editor.grabKeyboardFocus();
                safe->editor.selectAll();
            }
        });
}

void TempoPopover::showValue()
{
    editor.setText (TempoButton::format (processor.getRecordTempo()), dontSendNotification);
    editor.applyColourToAllText (processor.hasHostTempo() ? colour::muted : colour::text);
    editor.selectAll();
    typed = false;
    repaint();
}

void TempoPopover::step (double delta)
{
    const double v = jlimit (20.0, 300.0, std::round (processor.getRecordTempo()) + delta);
    apply (v);
    showValue();
    editor.grabKeyboardFocus();
}

void TempoPopover::commitTyped()
{
    // getippt = der Text weicht vom aktuellen Tempo ab (TextEditor meldet Änderungen erst asynchron)
    if (editor.getText().trim() == TempoButton::format (processor.getRecordTempo()))
        return;
    const auto text = editor.getText().replaceCharacter (',', '.').trim();
    const double v = text.getDoubleValue();
    if (text.isNotEmpty() && v >= 20.0 && v <= 300.0)
        apply (std::round (v * 10.0) / 10.0);
    typed = false;
}

void TempoPopover::close()
{
    if (auto* layer = PopoverLayer::find (*this))
        MessageManager::callAsync ([layer] { layer->close(); });
}

void TempoPopover::textEditorReturnKeyPressed (TextEditor&)
{
    commitTyped();
    showValue();
    close();
}

void TempoPopover::textEditorEscapeKeyPressed (TextEditor&)
{
    showValue();   // Eingabe verwerfen
    close();
}

bool TempoPopover::keyPressed (const KeyPress& k)
{
    if (k.getKeyCode() == KeyPress::upKey)   { step (1.0);  return true; }
    if (k.getKeyCode() == KeyPress::downKey) { step (-1.0); return true; }
    if (k == KeyPress::escapeKey)            { showValue(); close(); return true; }
    return false;
}

void TempoPopover::timerCallback()
{
    // Tempo kann sich anderswo ändern (DAW, anderes Tier): ohne Tippen immer den aktuellen Wert zeigen
    if (! typed && editor.getText() != TempoButton::format (processor.getRecordTempo()))
        showValue();
}

void TempoPopover::resized()
{
    auto c = contentArea();
    c.removeFromTop (18 + 8);
    auto row = c.removeFromTop (40);
    minus.setBounds (row.removeFromLeft (40));
    plus.setBounds (row.removeFromRight (40));
    row.reduce (8, 0);
    editor.setBounds (row.withTrimmedRight (34).withSizeKeepingCentre (row.getWidth() - 40, 26));
    c.removeFromTop (8);
    tap.setBounds (c.removeFromTop (34));
}

void TempoPopover::paint (Graphics& g)
{
    PopoverPanel::paint (g);
    const auto c = contentArea().toFloat();
    g.setColour (colour::muted);
    g.setFont (font (11.5f, Weight::bold));
    g.drawText (pb::tr ("cb.rec.tempo"), c.withHeight (18.0f).withTrimmedLeft (4.0f), Justification::centredLeft, false);
    if (processor.hasHostTempo())
        g.drawText (pb::tr ("cb.rec.fromHost"), c.withHeight (18.0f).withTrimmedRight (4.0f), Justification::centredRight, false);

    const auto well = Rectangle<float> ((float) minus.getRight() + 8.0f, (float) minus.getY(), (float) (plus.getX() - minus.getRight()) - 16.0f, 40.0f);
    g.setColour (colour::field);
    g.fillRoundedRectangle (well, 8.0f);
    if (editor.hasKeyboardFocus (true))
    {
        g.setColour (colour::focusRing);
        g.drawRoundedRectangle (well.reduced (1.0f), 8.0f, 2.0f);
    }
    g.setColour (colour::muted);
    g.setFont (font (11.0f, Weight::semiBold));
    g.drawText ("BPM", well.withTrimmedRight (10.0f), Justification::centredRight, false);
}

//==============================================================================
DrumLanes::DrumLanes (HummingbirdProcessor& p) : processor (p)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void DrumLanes::refresh() { repaint(); }

int DrumLanes::noteFor (int lane) const
{
    const char* id[3] = { "kickNote", "snareNote", "hatNote" };
    return (int) std::lround (processor.params.getRawParameterValue (id[jlimit (0, 2, lane)])->load());
}

double DrumLanes::visibleBeats() const
{
    const auto [num, den] = processor.getTimeSignature();
    const double bar = 4.0 / (double) jmax (1, den) * (double) jmax (1, num);
    double end = 0.0;
    for (const auto& d : processor.getSequence (2).drums)
        end = jmax (end, d.end());
    if (recording)
        end = jmax (end, recordHead);
    return jmax (2.0, std::ceil (end / bar - 1.0e-6)) * bar;
}

Rectangle<float> DrumLanes::laneArea (int lane) const
{
    const auto b = getLocalBounds().toFloat();
    const float h = std::floor (b.getHeight() * 0.88f / 3.0f);
    return { b.getX(), b.getY() + (float) lane * h, b.getWidth(), h };
}

int DrumLanes::laneAt (float y) const
{
    for (int i = 0; i < 3; ++i)
        if (laneArea (i).contains (laneArea (i).getX() + 1.0f, y))
            return i;
    return -1;
}

float DrumLanes::xForBeat (double beat) const
{
    const float x0 = labelWidth, w = (float) getWidth() - labelWidth;
    return x0 + (float) (beat / visibleBeats()) * w;
}

double DrumLanes::beatAt (float x) const
{
    return (x - labelWidth) / ((float) getWidth() - labelWidth) * visibleBeats();
}

int DrumLanes::hitAt (Point<float> p) const
{
    return hitAt (p, processor.getSequence (2).drums);
}

int DrumLanes::hitAt (Point<float> p, const std::vector<hb::Note>& drums) const
{
    const int lane = laneAt (p.y);
    if (lane < 0 || p.x < labelWidth)
        return -1;
    const float stepW = xForBeat (0.25) - xForBeat (0.0);
    const float r = jlimit (12.0f, 26.0f, stepW * 0.95f) * 0.5f + 3.0f;
    for (int i = (int) drums.size() - 1; i >= 0; --i)
    {
        int l = -1;
        for (int k = 0; k < 3; ++k)
            if (noteFor (k) == drums[(size_t) i].pitch) l = k;
        if (l != lane)
            continue;
        const float cx = xForBeat (drums[(size_t) i].start) + stepW * 0.5f;
        if (std::abs (p.x - cx) <= jmax (r, stepW * 0.5f))
            return i;
    }
    return -1;
}

void DrumLanes::mouseDown (const MouseEvent& e)
{
    dragIndex = -1;
    dragMoved = false;
    const int lane = laneAt (e.position.y);
    if (lane < 0 || e.position.x < labelWidth)
        return;

    const int hit = hitAt (e.position);
    if (e.mods.isPopupMenu())
    {
        // Radiergummi: Klick löscht den Treffer darunter, Ziehen löscht fortlaufend; ein Undo-Schritt beim Loslassen
        working = processor.getSequence (2);
        erasing = true;
        erasedRects.clear();
        lastErasePos = e.position;
        eraseAlong (e.position, e.position);
        return;
    }

    working = processor.getSequence (2);
    const double step = grid > 0.0 ? grid : 0.25;
    if (hit >= 0)
    {
        dragIndex = hit;   // Ziehen verschiebt
        return;
    }

    // Klick ins Leere: Treffer setzen (am Raster)
    const int note = noteFor (lane);
    const double start = jmax (0.0, std::floor (beatAt (e.position.x) / step) * step);
    working.drums.push_back ({ note, start, step, 100 });
    dragIndex = (int) working.drums.size() - 1;
    dragMoved = true;   // neu: beim Loslassen übernehmen
    processor.playNotes (2, { note }, 100, 0.15);
    repaint();
}

void DrumLanes::eraseAlong (Point<float> from, Point<float> to)
{
    const int steps = jmax (1, (int) std::ceil (from.getDistanceFrom (to) / 3.0f));
    const float stepW = xForBeat (0.25) - xForBeat (0.0);
    const float d = jlimit (12.0f, 26.0f, stepW * 0.95f);
    for (int k = 0; k <= steps; ++k)
    {
        const auto p = from + (to - from) * ((float) k / (float) steps);
        const int hit = hitAt (p, working.drums);
        if (hit < 0)
            continue;
        const auto lane = laneArea (laneAt (p.y));
        erasedRects.push_back (Rectangle<float> (d, d).withCentre ({ xForBeat (working.drums[(size_t) hit].start) + stepW * 0.5f, lane.getCentreY() }));
        working.drums.erase (working.drums.begin() + hit);
    }
    repaint();
}

void DrumLanes::mouseDrag (const MouseEvent& e)
{
    if (erasing)
    {
        eraseAlong (lastErasePos, e.position);
        lastErasePos = e.position;
        return;
    }
    if (! isPositiveAndBelow (dragIndex, (int) working.drums.size()) || e.getDistanceFromDragStart() < 3)
        return;
    const double step = grid > 0.0 ? grid : 0.25;
    auto& d = working.drums[(size_t) dragIndex];
    d.start = jlimit (0.0, visibleBeats() - step, std::floor (beatAt (e.position.x) / step) * step);
    dragMoved = true;
    repaint();   // während des Ziehens zeigt paint die Arbeitskopie
}

void DrumLanes::mouseUp (const MouseEvent&)
{
    if (erasing)
    {
        erasing = false;
        if (! erasedRects.empty())
            processor.setSequence (working, pb::tr ((int) erasedRects.size() == 1 ? "hb.undo.deleteNote" : "hb.undo.deleteNotes"), false, 2);
        erasedRects.clear();
        repaint();
        return;
    }
    if (dragMoved && isPositiveAndBelow (dragIndex, (int) working.drums.size()))
    {
        auto seq = working;
        hb::sequence::sort (seq.drums);
        dragIndex = -1;
        processor.setSequence (seq, pb::tr ("hb.undo.addNote"), false, 2);   // mit Undo
    }
    dragIndex = -1;
    dragMoved = false;
    repaint();
}

void DrumLanes::mouseDoubleClick (const MouseEvent& e)
{
    const int hit = hitAt (e.position);
    if (hit < 0)
        return;
    auto seq = processor.getSequence (2);
    seq.drums.erase (seq.drums.begin() + hit);
    processor.setSequence (seq, pb::tr ("hb.undo.deleteNote"), false, 2);
}

void DrumLanes::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    {
        Path clip;
        clip.addRoundedRectangle (b, 12.0f);
        g.reduceClipRegion (clip);
    }
    g.setColour (theme::pick (Colour (0xfff7faf8), Colour (0xff1f2422)));
    g.fillRect (b);

    const Colour colours[3] = { colour::kick, colour::snare, colour::hihat };
    const char* names[3] = { "Kick", "Snare", "Hi-Hat" };
    const auto& seq = dragIndex >= 0 || erasing ? working : processor.getSequence (2);
    const double beats = visibleBeats();
    const auto [num, den] = processor.getTimeSignature();
    const double beatLen = 4.0 / (double) jmax (1, den), bar = beatLen * (double) jmax (1, num);
    const auto lanesBottom = laneArea (2).getBottom();

    for (int lane = 0; lane < 3; ++lane)
    {
        const auto r = laneArea (lane);
        if (lane == 1)
        {
            g.setColour (theme::pick (Colour (0xffebf2ee), Colour (0xff252b28)));
            g.fillRect (r);
        }
        g.setColour (colour::text);
        g.setFont (font (14.0f, Weight::bold));
        g.drawText (names[lane], r.withX (14.0f).withWidth (labelWidth - 14.0f).withTrimmedBottom (r.getHeight() * 0.5f - 2.0f).withTrimmedTop (r.getHeight() * 0.5f - 22.0f),
                    Justification::bottomLeft, false);
        g.setColour (colour::muted);
        g.setFont (numberFont (11.0f, Weight::semiBold));
        g.drawText (String (noteFor (lane)) + String::fromUTF8 (" \xc2\xb7 ") + noteName (noteFor (lane)),
                    Rectangle<float> (14.0f, r.getCentreY() + 2.0f, labelWidth - 14.0f, 16.0f), Justification::centredLeft, false);
    }
    g.setColour (theme::pick (Colour (0xffdde5e0), Colour (0xff34403a)));
    g.fillRect (0.0f, lanesBottom, b.getWidth(), 1.0f);

    // Raster: Takt, Schlag, Sechzehntel
    for (double t = 0.0; t <= beats + 1.0e-9; t += 0.25)
    {
        const float x = xForBeat (t);
        const bool isBar = std::abs (std::fmod (t + 1.0e-6, bar)) < 1.0e-4;
        const bool isBeat = std::abs (std::fmod (t + 1.0e-6, beatLen)) < 1.0e-4;
        // wie in der Piano-Roll: Takte klar, Schläge mittel, Sechzehntel leicht (in Frosch-Grün)
        g.setColour (theme::isDark() ? (isBar ? Colour (0xff6f8c7d) : isBeat ? Colour (0xff435249) : Colour (0xff2e3732))
                                     : (isBar ? Colour (0xff86a294) : isBeat ? Colour (0xffc2d1c8) : Colour (0xffe3eae6)));
        g.fillRect (x - (isBar ? 0.25f : 0.0f), 0.0f, isBar ? 1.5f : 1.0f, b.getHeight());
    }

    const double head = recording ? recordHead : playhead;
    const bool showHead = recording || playing;
    const float stepW = xForBeat (0.25) - xForBeat (0.0);
    const float d = jlimit (12.0f, 26.0f, stepW * 0.95f);

    int frogLane = -1;
    float frogX = 0.0f;
    for (const auto& n : seq.drums)
    {
        int lane = -1;
        for (int i = 0; i < 3; ++i)
            if (noteFor (i) == n.pitch) lane = i;
        if (lane < 0)
            lane = n.pitch <= 36 ? 0 : n.pitch <= 40 ? 1 : 2;
        const auto r = laneArea (lane);
        const float cx = xForBeat (n.start) + stepW * 0.5f;
        const bool active = showHead && head >= n.start && head < n.start + 0.25;
        const float dd = active ? d * 1.45f : d;
        const auto circle = Rectangle<float> (dd, dd).withCentre ({ cx, r.getCentreY() });
        if (active)
        {
            for (int k = 3; k >= 1; --k)
            {
                g.setColour (colours[lane].withAlpha (0.15f));
                g.fillEllipse (circle.expanded ((float) k * 3.0f));
            }
            g.setColour (colour::card);
            g.fillEllipse (circle.expanded (3.0f));
            frogLane = lane;
            frogX = cx;
        }
        g.setColour (colours[lane]);
        g.fillEllipse (circle);
    }

    for (const auto& r : erasedRects)   // Radiergummi: gerade gelöschte Treffer kurz rot
    {
        g.setColour (colour::record.withAlpha (0.2f));
        g.fillEllipse (r);
        g.setColour (colour::record.withAlpha (0.75f));
        g.drawEllipse (r.reduced (0.6f), 1.2f);
    }

    if (showHead)
    {
        const float x = xForBeat (head);
        g.setColour (colour::playhead.withAlpha (0.25f));
        g.fillRect (x - 2.0f, 0.0f, 6.0f, b.getHeight());
        g.setColour (colour::playhead);
        g.fillRect (x - 1.0f, 0.0f, 2.0f, b.getHeight());
        const auto lane = laneArea (frogLane >= 0 ? frogLane : 1);
        drawFrogIcon (g, Rectangle<float> (40.0f, 40.0f).withCentre ({ frogLane >= 0 ? frogX : x, lane.getCentreY() - d * 1.45f * 0.5f - 22.0f }));
    }
}

//==============================================================================
ChordEditor::ChordEditor (HummingbirdProcessor& p, PianoRoll& r) : processor (p), roll (r)
{
    for (auto* b : { &all, &none, &erase })
    {
        b->setAnimal (Animal::bee);
        addAndMakeVisible (*b);
    }
    all.onClick = [this]
    {
        std::vector<int> s;
        for (int i = 0; i < (int) processor.getSequence (1).chords.size(); ++i) s.push_back (i);
        roll.setSelectedChords (s);
    };
    none.onClick = [this] { roll.setSelectedChords ({}); };
    erase.onClick = [this]
    {
        auto seq = processor.getSequence (1);
        for (int i : roll.getSelectedChords())
            if (isPositiveAndBelow (i, (int) seq.chords.size()))
            {
                seq.chords[(size_t) i].root = -1;   // Slot bleibt mit Start und Länge, wird leer
                seq.chords[(size_t) i].custom.clear();
            }
        processor.setSequence (seq, pb::tr ("hb.undo.chordDelete"), false, 1);
        roll.setSelectedChords ({});
    };
    erase.setTooltipKey ("cb.bee.delete.tip");

    notes.setAnimal (Animal::bee);
    notes.setStyle (7.0f, 3.0f, 12.5f);
    typeAttachment = std::make_unique<ParameterAttachment> (*processor.params.getParameter ("chordType"),
                                                            [this] (float v) { notes.setSelected (roundToInt (v) == hb::chords::diatonicSeventh ? 1 : 0); });
    typeAttachment->sendInitialUpdate();
    notes.onChange = [this] (int i) { processor.setChordsFour (i == 1); };
    notes.setTooltipKey ("cb.bee.notes.tip");
    addAndMakeVisible (notes);

    keyOnly.setAnimal (Animal::bee);
    keyOnly.setValue (true);
    keyOnly.onChange = [this] (bool) { selectionChanged(); };
    keyOnly.setTooltipKey ("cb.bee.keyOnly.tip");
    addAndMakeVisible (keyOnly);

    piano = std::make_unique<RootPiano> (Animal::bee, -1, processor.getKeyRoot(), processor.getKeyScale(), false);
    piano->onPick = [this] (int r)
    {
        int t = sameType >= 0 ? sameType : 0;
        if (keyOnly.getValue() && ! hb::harmony::fitsKey (r, t, processor.getKeyRoot(), processor.getKeyScale()))
        {
            t = 0;
            for (const auto& c : processor.degreeChordsForKey())
                if (c.root == r) { t = processor.getChordsFour() ? c.seventh : c.triad; break; }
        }
        apply (r, t);
    };
    addAndMakeVisible (*piano);
    setMouseCursor (MouseCursor::NormalCursor);
    selectionChanged();
}

void ChordEditor::selectionChanged()
{
    const auto& chords = processor.getSequence (1).chords;
    sameRoot = sameType = firstRoot = firstType = -1;
    bool first = true, sameR = true, sameT = true;
    for (int i : roll.getSelectedChords())
    {
        if (! isPositiveAndBelow (i, (int) chords.size()) || chords[(size_t) i].isEmpty())
            continue;
        const auto& c = chords[(size_t) i];
        if (first) { firstRoot = c.root; firstType = c.quality; first = false; }
        sameR = sameR && c.root == firstRoot;
        sameT = sameT && c.quality == firstType;
    }
    if (! first)
    {
        sameRoot = sameR ? firstRoot : -1;
        sameType = sameT ? firstType : -1;
    }
    piano->keyOnly = keyOnly.getValue();
    piano->setKey (processor.getKeyRoot(), processor.getKeyScale());
    piano->setSelected (sameRoot);
    const bool any = ! roll.getSelectedChords().empty();
    for (Component* c : std::initializer_list<Component*> { piano.get(), &erase, &keyOnly })
        c->setEnabled (any);
    piano->setAlpha (any ? 1.0f : 0.4f);
    repaint();
}

void ChordEditor::apply (int root, int type)
{
    auto seq = processor.getSequence (1);
    for (int i : roll.getSelectedChords())
        if (isPositiveAndBelow (i, (int) seq.chords.size()))
        {
            auto& c = seq.chords[(size_t) i];
            c.root = root;
            c.quality = type;
            c.notes = processor.getChordsFour() ? 4 : 3;
            c.custom.clear();   // Grundton/Art gewählt: Töne wieder aus dem Akkord
        }
    const auto selection = roll.getSelectedChords();
    processor.setSequence (seq, pb::tr ("hb.undo.chordEdit"), false, 1);
    roll.setSelectedChords (selection);
    preview();
}

void ChordEditor::preview()
{
    const auto& chords = processor.getSequence (1).chords;
    const auto sel = roll.getSelectedChords();
    if (sel.empty() || ! isPositiveAndBelow (sel.front(), (int) chords.size()))
        return;
    auto tones = chords[(size_t) sel.front()].pitches();
    processor.playNotes (1, tones, 90, 0.6);
}

Rectangle<float> ChordEditor::typeCell (int t) const
{
    const float w = ((float) getWidth() - 12.0f) / 3.0f;
    return { (float) (t % 3) * (w + 6.0f), (float) typesTop + (float) (t / 3) * 35.0f, w, 30.0f };
}

void ChordEditor::mouseMove (const MouseEvent& e)
{
    int h = -1;
    for (int t = 0; t < 12; ++t)
        if (typeCell (t).contains (e.position)) h = t;
    if (h != hoverType) { hoverType = h; repaint(); }
    setMouseCursor (h >= 0 ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}

void ChordEditor::mouseUp (const MouseEvent& e)
{
    if (roll.getSelectedChords().empty())
        return;
    const int rootNow = sameRoot >= 0 ? sameRoot : firstRoot >= 0 ? firstRoot : processor.getKeyRoot();
    for (int t = 0; t < 12; ++t)
        if (typeCell (t).contains (e.position))
        {
            if (keyOnly.getValue() && ! hb::harmony::fitsKey (rootNow, t, processor.getKeyRoot(), processor.getKeyScale()))
                return;
            apply (rootNow, t);
            return;
        }
}

void ChordEditor::resized()
{
    auto b = getLocalBounds();
    auto head = b.removeFromTop (28);
    none.setBounds (head.removeFromRight (56));
    head.removeFromRight (8);
    all.setBounds (head.removeFromRight (40));
    b.removeFromTop (30);
    keyOnly.setBounds (b.removeFromTop (24).withWidth (200));
    b.removeFromTop (12);
    notesTop = b.getY();
    notes.setBounds (b.removeFromTop (32).withTrimmedLeft (60));
    b.removeFromTop (12);
    b.removeFromTop (20);
    piano->setTopLeftPosition (b.getX() + (b.getWidth() - piano->getWidth()) / 2, b.getY());
    b.removeFromTop (piano->getHeight() + 12);
    b.removeFromTop (20);
    typesTop = b.getY();
    b.removeFromTop (4 * 35 + 8);
    b.removeFromTop (52 + 10);
    erase.setBounds (b.removeFromTop (30));
}

void ChordEditor::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const auto& chords = processor.getSequence (1).chords;
    const auto sel = roll.getSelectedChords();
    const bool any = ! sel.empty();

    g.setColour (colour::text);
    g.setFont (font (15.0f, Weight::bold));
    g.drawText (pb::tr ("cb.card.chord"), b.withHeight (28.0f), Justification::centredLeft, false);

    String text;
    if (chords.empty())                 text = pb::tr ("cb.bee.sel.first");
    else if (sel.empty())               text = pb::tr ("cb.bee.sel.tap");
    else if (sel.size() == 1)
    {
        const auto& c = chords[(size_t) jlimit (0, (int) chords.size() - 1, sel.front())];
        text = c.isEmpty() ? pb::tr ("cb.bee.sel.empty") : pb::tr ("cb.bee.sel.note", sel.front() + 1, noteName (c.melody));
    }
    else                                text = pb::tr ("cb.bee.sel.many", (int) sel.size());
    g.setColour (colour::muted);
    g.setFont (font (12.0f, Weight::bold));
    g.drawText (text, Rectangle<float> (0.0f, 32.0f, b.getWidth(), 18.0f), Justification::centredLeft, false);

    const auto label = [&g] (const String& key, float y)
    {
        g.setColour (colour::muted);
        g.setFont (font (11.5f, Weight::bold));
        g.drawText (pb::tr (key), Rectangle<float> (0.0f, y, 200.0f, 16.0f), Justification::centredLeft, false);
    };
    label ("cb.key.root", (float) piano->getY() - 20.0f);
    g.setColour (colour::text);
    g.setFont (font (12.0f, Weight::bold));
    g.drawText (pb::tr ("cb.bee.notes"), Rectangle<float> (0.0f, (float) notesTop, 58.0f, 32.0f), Justification::centredLeft, false);
    label ("cb.bee.type", (float) typesTop - 20.0f);

    // Arten
    const int rootNow = sameRoot >= 0 ? sameRoot : firstRoot >= 0 ? firstRoot : processor.getKeyRoot();
    for (int t = 0; t < 12; ++t)
    {
        const auto r = typeCell (t);
        const bool off = ! any || (keyOnly.getValue() && ! hb::harmony::fitsKey (rootNow, t, processor.getKeyRoot(), processor.getKeyScale()));
        const bool active = any && sameType == t;
        Graphics::ScopedSaveState s (g);
        if (off) g.setOpacity (0.3f);
        if (active)
        {
            const auto& q = qualityStyle (hb::harmony::type (t).quality);
            g.setColour (q.light);
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (q.c);
            g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
            g.fillRect (r.withTop (r.getBottom() - 1.0f).reduced (4.0f, 0.0f));
        }
        else
            drawKey (g, r, t == hoverType && ! off, false);
        g.setColour (colour::keyText);
        g.setFont (font (12.0f, Weight::bold));
        g.drawText (chordTypeLabel (t), r, Justification::centred, false);
    }

    // Vorschau
    const auto box = Rectangle<float> (0.0f, typeCell (11).getBottom() + 12.0f, b.getWidth(), 52.0f);
    g.setColour (colour::ink);
    g.fillRoundedRectangle (box, 10.0f);
    const int shownRoot = sameRoot >= 0 ? sameRoot : firstRoot;
    const int shownType = sameType >= 0 ? sameType : firstType;
    if (shownRoot >= 0 && shownType >= 0 && shownType < 12)
    {
        const auto& q = qualityStyle (hb::harmony::type (shownType).quality);
        g.setColour (q.light);
        g.setFont (font (28.0f, Weight::extraBold));
        g.drawText (chordName (shownRoot, shownType), box.reduced (12.0f, 0.0f), Justification::centredLeft, false);
        float x = box.getX() + 106.0f;
        const auto& ti = hb::harmony::type (shownType);
        for (int k = 0; k < ti.count; ++k)
        {
            const auto n = pitchClassName (shownRoot + ti.iv[(size_t) k]);
            const float w = GlyphArrangement::getStringWidth (font (11.5f, Weight::bold), n) + 16.0f;
            const auto pill = Rectangle<float> (x, box.getCentreY() - 9.0f, w, 18.0f);
            g.setColour (k == 3 ? colour::bumblebee : q.c);
            g.fillRoundedRectangle (pill, 9.0f);
            g.setColour (colour::ink);   // dunkle Schrift auf der farbigen Pille, in beiden Modi
            g.setFont (font (11.5f, Weight::bold));
            g.drawText (n, pill, Justification::centred, false);
            x += w + 5.0f;
        }
    }
    else
    {
        g.setColour (Colours::white.withAlpha (0.4f));
        g.setFont (font (28.0f, Weight::extraBold));
        g.drawText (String::fromUTF8 ("\xe2\x80\x93"), box.reduced (12.0f, 0.0f), Justification::centredLeft, false);
    }
}

//==============================================================================
RecordView::RecordView (HummingbirdProcessor& p, Animal a) : processor (p), animal (a), daw (p)
{
    for (auto* c : std::initializer_list<Clickable*> { &record, &play, &countIn, &metronome, &bpm, &grid, &quantizeButton, &toKeyButton,
                                                       &findKeyButton, &daw, &analysis })
        c->setAnimal (animal);

    record.setTooltipKey ("cb.rec.record.tip");
    record.onClick = [this]
    {
        if (processor.isRecording()) processor.stopRecording();
        else processor.startRecording (animal == Animal::frog ? HummingbirdProcessor::recordDrums
                                       : animal == Animal::bee ? HummingbirdProcessor::recordMelodyChords   // Akkorde gleich dazu
                                                               : HummingbirdProcessor::recordMelody);
        updateButtons();
    };
    play.setIcon (Icon::play, colour::keyText, 14.0f);
    play.setTooltipKey ("cb.rec.play.tip");
    play.onClick = [this]
    {
        if (processor.isPreviewing()) processor.stopPreview();
        else processor.startPreview (roll != nullptr ? roll->getStartBeat() : 0.0,   // nur die Spur dieses Tiers
                                     animal == Animal::hummingbird ? HummingbirdProcessor::previewMelody
                                     : animal == Animal::bee       ? HummingbirdProcessor::previewChords
                                                                   : HummingbirdProcessor::previewDrums);
        updateButtons();
    };
    countIn.setIcon (Icon::countIn, colour::keyText, 16.0f);
    countIn.setTooltipKey ("cb.rec.countIn.tip");
    countIn.onClick = [this] { processor.setCountIn (! processor.getCountIn()); updateButtons(); };
    metronome.setIcon (Icon::metronome, colour::keyText, 16.0f);
    metronome.setTooltipKey ("cb.rec.metronome.tip");
    metronome.onClick = [this] { processor.setMetronome (! processor.getMetronome()); updateButtons(); };

    bpm.onClick = [this] { showTempoPopover(); };

    grid.setLabelKey ("cb.rec.grid");
    grid.setText ("1/16");
    grid.setTooltipKey ("cb.rec.grid.tip");
    grid.onClick = [this] { showGridMenu(); };
    quantizeButton.setTooltipKey ("cb.rec.quantize.tip");
    quantizeButton.onClick = [this] { quantize(); };
    toKeyButton.setTooltipKey ("cb.rec.toKey.tip");
    toKeyButton.onClick = [this] { toKey(); };

    findKeyButton.setTooltipKey ("cb.rec.findKey.tip");
    findKeyButton.onClick = [this] { showKeyFinder(); };

    daw.setIcon (Icon::download, style (animal).accent, 15.0f);
    daw.onClick = [this]
    {
        auto chooserDir = File (processor.uiState.getProperty ("midiFolder", File::getSpecialLocation (File::userMusicDirectory).getFullPathName()).toString());
        auto chooser = std::make_shared<FileChooser> (pb::tr ("hb.saveMidi.title"), chooserDir.getChildFile ("Critter Band.mid"), "*.mid");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                              [this, chooser] (const FileChooser& fc)
                              {
                                  auto file = fc.getResult();
                                  if (file == File())
                                      return;
                                  file = file.withFileExtension ("mid");
                                  processor.uiState.setProperty ("midiFolder", file.getParentDirectory().getFullPathName(), nullptr);
                                  if (! hb::sequence::writeMidiFile (processor.getSequence ((int) animal), file, DawButton::channels (processor)))
                                      AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, pb::tr ("hb.saveMidi.title"),
                                                                        pb::tr ("hb.saveMidi.failed", file.getFullPathName()));
                              });
    };

    analysis.setIcon (Icon::sliders, colour::keyText, 16.0f);
    analysis.setTooltipKey ("cb.rec.analysis.tip");
    analysis.onClick = [this] { showAnalysisSettings(); };

    for (Component* c : std::initializer_list<Component*> { &record, &play, &countIn, &metronome, &bpm, &daw })
        addAndMakeVisible (c);

    if (animal == Animal::frog)
    {
        lanes = std::make_unique<DrumLanes> (processor);
        addAndMakeVisible (*lanes);
        addAndMakeVisible (grid);
        addAndMakeVisible (quantizeButton);
    }
    else
    {
        roll = std::make_unique<PianoRoll> (processor, animal == Animal::bee ? PianoRoll::Mode::chords : PianoRoll::Mode::melody);
        addAndMakeVisible (*roll);
        addAndMakeVisible (analysis);
        if (animal == Animal::bee)
        {
            chordEditor = std::make_unique<ChordEditor> (processor, *roll);
            addAndMakeVisible (*chordEditor);
            roll->onChordSelectionChanged = [this] { chordEditor->selectionChanged(); };
            roll->onGenerate = [this] { processor.generateChords(); };
        }
        // Hummingbird und Bee: dieselben Werkzeuge, dazu "Tonart finden"
        addAndMakeVisible (grid);
        addAndMakeVisible (quantizeButton);
        addAndMakeVisible (toKeyButton);
        addAndMakeVisible (findKeyButton);
    }

    gridBeats = jlimit (0.0625, 1.0, (double) processor.uiState.getProperty ("grid", 0.25));
    grid.setText ("1/" + String (roundToInt (4.0 / gridBeats)));
    if (roll != nullptr) roll->setGrid (gridBeats);
    if (lanes != nullptr) lanes->setGrid (gridBeats);

    processor.addChangeListener (this);
    updateButtons();
}

RecordView::~RecordView()
{
    processor.removeChangeListener (this);
}

void RecordView::languageChanged()
{
    repaint();
}

void RecordView::changeListenerCallback (ChangeBroadcaster*)
{
    if (roll != nullptr)
    {
        roll->refresh();
        const auto count = processor.getSequence ((int) animal).notes.size();
        if ((lastNoteCount == 0 && count > 0) || (! processor.isAnalysing() && fitPending && count > 0))
        {
            roll->zoomToFit();
            fitPending = false;
        }
        lastNoteCount = count;
    }
    if (lanes != nullptr)
        lanes->refresh();
    if (chordEditor != nullptr)
        chordEditor->selectionChanged();
    updateButtons();
}

void RecordView::applyTempo (double value)
{
    if (processor.hasHostTempo() || value < 20.0 || value > 300.0)
    {
        updateButtons();
        return;
    }
    processor.setUserBpm (value);

    // vorhandene Spur: Noten bleiben zeitlich am Gesang, das Raster streckt sich
    auto seq = processor.getSequence ((int) animal);
    const double target = processor.getUserBpm();
    if (! processor.isRecording() && (! seq.notes.empty() || ! seq.drums.empty()) && std::abs (target - seq.bpm) > 1.0e-3)
    {
        const double factor = target / seq.bpm;
        for (auto* list : { &seq.notes, &seq.drums })
            for (auto& n : *list) { n.start *= factor; n.length *= factor; }
        for (auto& c : seq.chords) { c.start *= factor; c.length *= factor; }
        seq.audioOffset *= factor;
        seq.bpm = target;
        processor.setSequence (seq, pb::tr ("hb.undo.tempo"), false, (int) animal);
    }
    updateButtons();
}

void RecordView::showTempoPopover()
{
    auto* layer = PopoverLayer::find (*this);
    if (layer == nullptr)
        return;
    auto pop = std::make_unique<TempoPopover> (processor, animal, [safe = SafePointer<RecordView> (this)] (double v)
    {
        if (safe != nullptr)
            safe->applyTempo (v);
    });
    auto* popPtr = pop.get();
    bpm.setOpen (true);
    layer->show (std::move (pop), layer->getLocalArea (&bpm, bpm.getLocalBounds()), true, false, 6,
                 [safe = SafePointer<RecordView> (this)] { if (safe != nullptr) safe->bpm.setOpen (false); });
    layer->beforeClose = [popPtr] { popPtr->commitTyped(); };
}

void RecordView::showGridMenu()
{
    auto* layer = PopoverLayer::find (*this);
    if (layer == nullptr)
        return;
    const double values[] = { 1.0, 0.5, 0.25, 0.125 };
    StringArray items { "1/4", "1/8", "1/16", "1/32" };
    int sel = 2;
    for (int i = 0; i < 4; ++i)
        if (std::abs (values[i] - gridBeats) < 1.0e-6) sel = i;
    grid.setOpen (true);
    layer->show (std::make_unique<ListPopover> (animal, items, sel, 120, [this, layer, items] (int i)
                 {
                     const double v[] = { 1.0, 0.5, 0.25, 0.125 };
                     gridBeats = v[i];
                     processor.uiState.setProperty ("grid", gridBeats, nullptr);
                     grid.setText (items[i]);
                     if (roll != nullptr) roll->setGrid (gridBeats);
                     if (lanes != nullptr) lanes->setGrid (gridBeats);
                     MessageManager::callAsync ([layer] { layer->close(); });
                 }),
                 layer->getLocalArea (&grid, grid.getLocalBounds()), true, false, 6,
                 [safe = SafePointer<RecordView> (this)] { if (safe != nullptr) safe->grid.setOpen (false); });
}

void RecordView::quantize()
{
    auto seq = processor.getSequence ((int) animal);
    if (animal == Animal::frog)
    {
        hb::sequence::quantize (seq.drums, gridBeats, false);
        processor.setSequence (seq, pb::tr ("hb.undo.quantize"), false, (int) animal);
        return;
    }
    const auto indices = roll->getSelectedOrAll();
    std::vector<hb::Note> subset;
    for (int i : indices) subset.push_back (seq.notes[(size_t) i]);
    hb::sequence::quantize (subset, gridBeats, true);
    if (subset.size() == indices.size())
        for (size_t k = 0; k < indices.size(); ++k)
            seq.notes[(size_t) indices[k]] = subset[k];
    hb::sequence::sort (seq.notes);
    processor.setSequence (seq, pb::tr ("hb.undo.quantize"), animal == Animal::bee, (int) animal);
}

void RecordView::toKey()
{
    auto seq = processor.getSequence ((int) animal);
    const auto indices = roll->getSelectedOrAll();
    std::vector<hb::Note> subset;
    for (int i : indices) subset.push_back (seq.notes[(size_t) i]);
    hb::sequence::snapToScale (subset, processor.getKeyRoot(), processor.getKeyScale());
    for (size_t k = 0; k < indices.size() && k < subset.size(); ++k)
        seq.notes[(size_t) indices[k]] = subset[k];
    processor.setSequence (seq, pb::tr ("hb.undo.toKey"), animal == Animal::bee, (int) animal);
}

namespace
{
    /** Tonart finden: passende Tonarten zu den gesetzten/aufgenommenen Noten, Klick übernimmt sie für das Projekt. */
    class KeyFinderPopover : public PopoverPanel
    {
    public:
        KeyFinderPopover (HummingbirdProcessor& p, Animal a) : processor (p), animal (a)
        {
            suggestions = hb::sequence::suggestKeys (processor.getSequence ((int) animal).notes, 5);
            setMouseCursor (MouseCursor::PointingHandCursor);
            setSize (280 + 2 * shadowMargin, 10 + 22 + 6 + jmax (1, (int) suggestions.size()) * 40 + 4 + 30 + 10 + 2 * shadowMargin);
        }

        Rectangle<float> row (int i) const
        {
            const auto c = contentArea().toFloat();
            return { c.getX(), c.getY() + 28.0f + 40.0f * (float) i, c.getWidth(), 38.0f };
        }

        void paint (Graphics& g) override
        {
            PopoverPanel::paint (g);
            const auto c = contentArea().toFloat();
            const auto& st = style (animal);
            g.setColour (colour::muted);
            g.setFont (font (11.5f, Weight::bold));
            g.drawText (pb::tr ("cb.key.find.title"), c.withHeight (22.0f).withTrimmedLeft (4.0f), Justification::centredLeft, false);

            if (suggestions.empty())
            {
                g.setFont (font (12.0f, Weight::semiBold));
                g.drawText (pb::tr ("cb.key.find.none"), row (0).reduced (4.0f, 0.0f), Justification::centredLeft, false);
            }
            const int currentRoot = processor.getKeyRoot(), currentScale = processor.getKeyScale();
            for (int i = 0; i < (int) suggestions.size(); ++i)
            {
                const auto& s = suggestions[(size_t) i];
                auto r = row (i);
                const bool current = s.root == currentRoot && s.scale == currentScale;
                if (current || i == hoverRow)
                {
                    g.setColour (current ? st.soft : colour::keyHover);
                    g.fillRoundedRectangle (r, 8.0f);
                }
                r = r.reduced (10.0f, 0.0f);
                const auto pct = r.removeFromRight (44.0f);
                g.setColour (colour::muted);
                g.setFont (numberFont (12.0f, Weight::bold));
                g.drawText (String (roundToInt (s.fit * 100.0f)) + " %", pct, Justification::centredRight, false);
                const auto bar = r.removeFromRight (70.0f).withSizeKeepingCentre (70.0f, 5.0f);
                g.setColour (colour::track);
                g.fillRoundedRectangle (bar, 2.5f);
                g.setColour (st.accent);
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * s.fit), 2.5f);
                g.setColour (colour::text);
                g.setFont (font (13.0f, Weight::bold));
                g.drawText (keyName (s.root, s.scale), r, Justification::centredLeft, true);
            }
            g.setColour (colour::muted);
            g.setFont (font (11.0f, Weight::semiBold));
            g.drawFittedText (pb::tr ("cb.key.find.hint"), Rectangle<int> ((int) c.getX() + 4, (int) c.getBottom() - 30, (int) c.getWidth() - 8, 30),
                              Justification::centredLeft, 2);
        }

        void mouseMove (const MouseEvent& e) override
        {
            int h = -1;
            for (int i = 0; i < (int) suggestions.size(); ++i)
                if (row (i).contains (e.position)) h = i;
            if (h != hoverRow) { hoverRow = h; repaint(); }
        }

        void mouseUp (const MouseEvent& e) override
        {
            for (int i = 0; i < (int) suggestions.size(); ++i)
                if (row (i).contains (e.position))
                {
                    processor.applyKey (suggestions[(size_t) i].root, suggestions[(size_t) i].scale);
                    if (auto* layer = PopoverLayer::find (*this))
                        MessageManager::callAsync ([layer] { layer->close(); });
                    return;
                }
        }

    private:
        HummingbirdProcessor& processor;
        Animal animal;
        std::vector<hb::sequence::KeySuggestion> suggestions;
        int hoverRow = -1;
    };
}

void RecordView::showKeyFinder()
{
    if (auto* layer = PopoverLayer::find (*this))
    {
        findKeyButton.setLatched (true);
        layer->show (std::make_unique<KeyFinderPopover> (processor, animal), layer->getLocalArea (&findKeyButton, findKeyButton.getLocalBounds()),
                     true, false, 6, [safe = SafePointer<RecordView> (this)] { if (safe != nullptr) safe->findKeyButton.setLatched (false); });
    }
}

namespace
{
    /** Analyse-Einstellungen (Regler-Icon am rechten Ende der Werkzeugleiste). */
    class AnalysisPopover : public PopoverPanel
    {
    public:
        AnalysisPopover (HummingbirdProcessor& p, Animal a) : processor (p), animal (a)
        {
            auto& s = processor.analysisSettings;
            setup (minLength, 30.0, 300.0, s.minNoteSeconds * 1000.0, " ms", "hb.analysis.minNote.tip");
            setup (gate, -75.0, -25.0, s.gateDb, " dB", "hb.analysis.gate.tip");
            setup (split, 3.0, 18.0, s.splitDb, " dB", "hb.analysis.split.tip");

            tuning.setAnimal (a);
            tuning.setValue (s.compensateTuning);
            tuning.setTooltipKey ("hb.analysis.tuning.tip");
            voice.setAnimal (a);
            voice.setValue (processor.previewWithVoice);
            voice.onChange = [this] (bool v) { processor.previewWithVoice = v; };
            voice.setTooltipKey ("hb.voice.tip");

            const auto [num, den] = processor.getTimeSignature();
            const String current = String (num) + "/" + String (den);
            meter.setAnimal (a);
            meter.setStyle (7.0f, 3.0f, 12.0f);
            meter.setSelected (jmax (0, meters.indexOf (current)));
            meter.onChange = [this] (int i)
            {
                processor.setTimeSignature (meters[i].getIntValue(), meters[i].fromFirstOccurrenceOf ("/", false, false).getIntValue());
            };
            meter.setEnabled (! processor.hasHostTimeSignature());

            run.setAnimal (a);
            run.setIcon (Icon::scan, colour::keyText, 14.0f);
            run.setEnabled (processor.hasRecording());
            run.onClick = [this]
            {
                store();
                processor.analyseRecording();
                if (auto* layer = PopoverLayer::find (*this))
                    MessageManager::callAsync ([layer] { layer->close(); });
            };
            for (Component* c : std::initializer_list<Component*> { &tuning, &voice, &meter, &run })
                addAndMakeVisible (c);
            setSize (320 + 2 * shadowMargin, 356 + 2 * shadowMargin);
        }

        ~AnalysisPopover() override { store(); }

        void paint (Graphics& g) override
        {
            PopoverPanel::paint (g);
            auto c = contentArea().toFloat();
            g.setColour (colour::muted);
            g.setFont (font (11.5f, Weight::bold));
            g.drawText (pb::tr ("hb.analysis.title"), c.withHeight (18.0f), Justification::centredLeft, false);
            const char* names[3] = { "hb.analysis.minNote", "hb.analysis.gate", "hb.analysis.split" };
            for (int i = 0; i < 3; ++i)
            {
                g.setColour (colour::muted);
                g.setFont (font (12.0f, Weight::semiBold));
                g.drawText (pb::tr (names[i]), Rectangle<float> (c.getX() + 4.0f, c.getY() + 26.0f + (float) i * 40.0f, 96.0f, 30.0f),
                            Justification::centredLeft, false);
            }
            g.drawText (pb::tr ("cb.rec.meter"), Rectangle<float> (c.getX() + 4.0f, (float) meter.getY(), 96.0f, 30.0f), Justification::centredLeft, false);
        }

        void resized() override
        {
            auto c = contentArea();
            int y = c.getY() + 26;
            for (auto* s : { &minLength, &gate, &split })
            {
                s->setBounds (c.getX() + 100, y, c.getWidth() - 100, 30);
                y += 40;
            }
            meter.setBounds (c.getX() + 100, y, c.getWidth() - 100, 32);
            y += 44;
            tuning.setBounds (c.getX() + 4, y, c.getWidth() - 4, 30);
            y += 36;
            voice.setBounds (c.getX() + 4, y, c.getWidth() - 4, 30);
            run.setBounds (c.getX(), c.getBottom() - 34, c.getWidth(), 34);
        }

    private:
        void setup (Slider& s, double lo, double hi, double value, const String& suffix, const String& tip)
        {
            s.setSliderStyle (Slider::LinearHorizontal);
            s.setTextBoxStyle (Slider::TextBoxRight, false, 62, 22);
            s.setRange (lo, hi, 1.0);
            s.setValue (value, dontSendNotification);
            s.setTextValueSuffix (suffix);
            s.setColour (Slider::thumbColourId, style (animal).ink);
            s.setColour (Slider::trackColourId, style (animal).accent);
            s.setColour (Slider::backgroundColourId, colour::cardBorder);
            s.setColour (Slider::textBoxTextColourId, colour::text);
            s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
            s.setTooltip (pb::tr (tip));
            addAndMakeVisible (s);
        }

        void store()
        {
            auto& s = processor.analysisSettings;
            s.minNoteSeconds = (float) minLength.getValue() / 1000.0f;
            s.gateDb = (float) gate.getValue();
            s.splitDb = (float) split.getValue();
            s.compensateTuning = tuning.getValue();
        }

        HummingbirdProcessor& processor;
        Animal animal;
        Slider minLength, gate, split;
        Toggle tuning { "hb.analysis.tuning", true }, voice { "hb.voice", true };
        StringArray meters { "2/4", "3/4", "4/4", "6/8" };
        Segmented meter { meters };
        Button run { "hb.analyse" };
    };
}

void RecordView::showAnalysisSettings()
{
    if (auto* layer = PopoverLayer::find (*this))
    {
        analysis.setLatched (true);
        layer->show (std::make_unique<AnalysisPopover> (processor, animal), layer->getLocalArea (&analysis, analysis.getLocalBounds()),
                     true, true, 6, [safe = SafePointer<RecordView> (this)] { if (safe != nullptr) safe->analysis.setLatched (false); });
    }
}

void RecordView::updateButtons()
{
    const bool rec = processor.isRecording();
    if (rec && processor.isCountingIn())
        record.setText (pb::tr ("cb.rec.countingIn", jmax (1, (int) std::ceil (processor.getCountInBeatsLeft()))));
    else if (rec)
        record.setTextKey ("cb.rec.stop");
    else if (processor.isAnalysing())
        record.setTextKey ("cb.rec.analysing");
    else
        record.setTextKey ("cb.rec.record");

    play.setIcon (processor.isPreviewing() ? Icon::pause : Icon::play, colour::keyText, 14.0f);
    play.setEnabled (! rec);
    countIn.setLatched (processor.getCountIn());
    metronome.setLatched (processor.getMetronome());
    bpm.setValue (processor.getRecordTempo(), processor.hasHostTempo());

    const auto& seq = processor.getSequence ((int) animal);
    const bool hasNotes = ! seq.notes.empty();
    quantizeButton.setEnabled (animal == Animal::frog ? ! seq.drums.empty() : hasNotes);
    toKeyButton.setEnabled (hasNotes && processor.getKeyScale() != hb::scales::chromatic);
    findKeyButton.setEnabled (hasNotes);
    daw.setEnabled (hasNotes || ! seq.drums.empty());
}

void RecordView::tick (double t)
{
    time = t;
    bpm.setValue (processor.getRecordTempo(), processor.hasHostTempo());
    const bool rec = processor.isRecording();
    const double recBpm = processor.getRecordTempo();
    const double recBeat = processor.getRecordingSeconds() * recBpm / 60.0;

    if (roll != nullptr)
    {
        if (rec && ! processor.isCountingIn())
        {
            fitPending = true;
            const float f = processor.getLiveEngine().displayFrequency;
            roll->pushRecordingPoint (recBeat, f > 0.0f ? hb::frequencyToMidi (f) : 0.0f);
            roll->setRecording (true, recBeat, processor.getRecordingSeconds());
        }
        else
            roll->setRecording (false, 0.0, 0.0);
        roll->setPlayhead (processor.getPreviewBeat(), processor.isPreviewing());
        roll->setTime (t);
    }
    if (lanes != nullptr)
    {
        lanes->setRecording (rec && ! processor.isCountingIn(), recBeat);
        lanes->setPlayhead (processor.getPreviewBeat(), processor.isPreviewing());
    }

    if (lastPreview != processor.isPreviewing() || lastRec != rec || rec || processor.isAnalysing())
    {
        lastPreview = processor.isPreviewing();
        lastRec = rec;
        updateButtons();
    }
}

void RecordView::resized()
{
    auto b = getLocalBounds().reduced (16);
    toolbarCard = b.removeFromTop (56);
    b.removeFromTop (12);
    if (animal == Animal::bee)
    {
        sideCard = b.removeFromRight (329);
        b.removeFromRight (12);
    }
    editorCard = b;

    auto bar = toolbarCard.reduced (12, 10);
    record.setBounds (bar.removeFromLeft (128));
    bar.removeFromLeft (4);
    play.setBounds (bar.removeFromLeft (36));
    bar.removeFromLeft (4);
    countIn.setBounds (bar.removeFromLeft (36));
    bar.removeFromLeft (4);
    metronome.setBounds (bar.removeFromLeft (36));
    bar.removeFromLeft (8);
    dividers[0] = bar.removeFromLeft (1);
    bar.removeFromLeft (8);
    bpm.setBounds (bar.removeFromLeft (104));
    bar.removeFromLeft (8);
    dividers[1] = bar.removeFromLeft (1);
    bar.removeFromLeft (8);

    if (animal != Animal::frog)
    {
        analysis.setBounds (bar.removeFromRight (36));
        bar.removeFromRight (6);
    }
    daw.setBounds (bar.removeFromRight (jmax (116, roundToInt (GlyphArrangement::getStringWidth (font (12.5f, Weight::bold), pb::tr ("cb.rec.daw"))) + 58)));

    const auto textWidth = [] (const Button& btn) { return roundToInt (GlyphArrangement::getStringWidth (font (12.5f, Weight::bold), btn.getText())) + 26; };
    grid.setBounds (bar.removeFromLeft (110));
    bar.removeFromLeft (6);
    quantizeButton.setBounds (bar.removeFromLeft (textWidth (quantizeButton)));
    if (animal != Animal::frog)
    {
        bar.removeFromLeft (6);
        toKeyButton.setBounds (bar.removeFromLeft (textWidth (toKeyButton)));
        bar.removeFromLeft (6);
        findKeyButton.setBounds (bar.removeFromLeft (textWidth (findKeyButton)));
    }

    const auto editorInner = editorCard.reduced (12);
    if (roll != nullptr) roll->setBounds (editorInner);
    if (lanes != nullptr) lanes->setBounds (editorInner);
    if (chordEditor != nullptr) chordEditor->setBounds (sideCard.reduced (14, 12));
}

double RecordView::dropBeatAt (Point<int> p) const
{
    double beat = -1.0;
    if (roll != nullptr && roll->isVisible() && roll->getBounds().contains (p))
        beat = roll->beatAtPoint ((p - roll->getPosition()).toFloat());
    else if (lanes != nullptr && lanes->isVisible() && lanes->getBounds().contains (p))
        beat = lanes->beatAtPoint ((p - lanes->getPosition()).toFloat());
    return beat < 0.0 ? -1.0 : std::round (beat / gridBeats) * gridBeats;
}

void RecordView::paintOverChildren (Graphics& g)
{
    if (dropMarker < 0.0)
        return;
    // Ablage-Marke: senkrechte Linie in der Tierfarbe, wo der Import beginnt
    const auto& st = style (animal);
    Rectangle<float> area;
    float x = 0.0f;
    if (roll != nullptr && roll->isVisible())
    {
        area = roll->noteArea().translated ((float) roll->getX(), (float) roll->getY());
        x = (float) roll->getX() + roll->xAtBeat (dropMarker);
    }
    else if (lanes != nullptr && lanes->isVisible())
    {
        area = lanes->getBounds().toFloat();
        x = (float) lanes->getX() + lanes->xAtBeat (dropMarker);
    }
    if (area.isEmpty() || x < area.getX() || x > area.getRight())
        return;
    g.setColour (st.accent.withAlpha (0.18f));
    g.fillRect (area.withX (x).withWidth (jmin (120.0f, area.getRight() - x)));
    g.setColour (st.accent);
    g.fillRect (x - 1.0f, area.getY(), 2.0f, area.getHeight());
}

void RecordView::paint (Graphics& g)
{
    drawCard (g, toolbarCard.toFloat());
    drawCard (g, editorCard.toFloat());
    if (animal == Animal::bee)
    {
        drawCard (g, sideCard.toFloat());
    }
    g.setColour (colour::cardBorder);
    for (auto d : dividers)
        g.fillRect (d.toFloat());
    // Rahmen um das Editorfeld
    g.setColour (colour::cardBorder);
    g.drawRoundedRectangle (editorCard.reduced (12).toFloat().expanded (0.5f), 12.0f, 1.0f);
}
}
