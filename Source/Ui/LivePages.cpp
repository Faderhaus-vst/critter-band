#include "LivePages.h"
#include "../Dsp/Yin.h"

using namespace juce;

namespace cb
{
//==============================================================================
LiveKey::LiveKey()
{
    setTooltipKey ("cb.live.tip");
    onClick = [this]
    {
        on = ! on;
        if (attachment != nullptr)
            attachment->setValueAsCompleteGesture (on ? 1.0f : 0.0f);
        repaint();
    };
}

void LiveKey::attach (RangedAudioParameter& p)
{
    attachment = std::make_unique<ParameterAttachment> (p, [this] (float v) { on = v > 0.5f; repaint(); });
    attachment->sendInitialUpdate();
}

void LiveKey::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawKey (g, r.reduced (0.5f), hover, down);
    r = r.reduced (12.0f, 0.0f);
    drawLed (g, { r.getX() + 5.0f, r.getCentreY() }, 10.0f, on ? ledColour : colour::ledOff, on);
    g.setColour (colour::text);
    g.setFont (font (14.0f, Weight::bold));
    g.drawText ("Live", r.withTrimmedLeft (20.0f), Justification::centredLeft, false);
    drawToggle (g, Rectangle<float> (42.0f, 24.0f).withCentre ({ r.getRight() - 21.0f, r.getCentreY() }), on, style (animal).ink);
}

//==============================================================================
FlatSlider::FlatSlider() : Slider (LinearHorizontal, NoTextBox)
{
    setMouseCursor (MouseCursor::PointingHandCursor);
}

void FlatSlider::paint (Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (10.0f, 0.0f);
    const float t = (float) valueToProportionOfLength (getValue());
    const auto track = Rectangle<float> (b.getX(), b.getCentreY() - 2.0f, b.getWidth(), 4.0f);
    g.setColour (colour::cardBorder);
    g.fillRoundedRectangle (track, 2.0f);
    g.setColour (style (animal).accent);
    g.fillRoundedRectangle (track.withWidth (b.getWidth() * t), 2.0f);
    const auto knob = Rectangle<float> (20.0f, 20.0f).withCentre ({ b.getX() + b.getWidth() * t, b.getCentreY() });
    g.setColour (theme::pick (Colours::white, Colour (0xffe6e8eb)));
    g.fillEllipse (knob);
    g.setColour (style (animal).accent);
    g.drawEllipse (knob.reduced (1.0f), 2.0f);
}

//==============================================================================
void LivePageBase::layout (int height, int first, int count, bool sideFull)
{
    cardHeight = height;
    firstCard = first;
    cardCount = count;
    auto b = getLocalBounds().reduced (16);
    if (sideFull)
    {
        sideCard = b.removeFromRight (300);
        b.removeFromRight (12);
    }
    auto bottom = b.removeFromBottom (cardHeight);
    b.removeFromBottom (12);
    if (! sideFull)
    {
        sideCard = b.removeFromRight (300);
        b.removeFromRight (12);
    }
    sceneCard = b;
    if (followWindow != nullptr)
    {
        // rechts neben dem Szenentitel
        const auto title = inner (sceneCard).withHeight (24);
        const int tx = title.getX() + roundToInt (GlyphArrangement::getStringWidth (font (15.0f, Weight::bold), sceneTitle())) + 12;
        const int bw = 26 + roundToInt (GlyphArrangement::getStringWidth (font (12.0f, Weight::semiBold), followButton.getText()));
        followButton.setBounds (tx, title.getY(), bw, 24);
    }
    const int w = (bottom.getWidth() - 12 * (count - 1)) / count;
    for (int i = 0; i < 3; ++i)
    {
        const int k = i - firstCard;   // Spalte
        cards[i] = (k < 0 || k >= count) ? Rectangle<int>()
                         : Rectangle<int> (bottom.getX() + k * (w + 12), bottom.getY(),
                                           k == count - 1 ? bottom.getRight() - (bottom.getX() + k * (w + 12)) : w, cardHeight);
    }
}

void LivePageBase::addFollowButton (PitchWindow& window)
{
    followWindow = &window;
    followButton.setFontSize (12.0f);
    followButton.setAnimal (animal);
    followButton.setTooltipKey ("cb.follow.tip");
    followButton.onClick = [this]
    {
        const bool follow = ! (bool) processor.uiState.getProperty ("pitchFollow", true);
        processor.uiState.setProperty ("pitchFollow", follow, nullptr);
        syncFollow();
    };
    addAndMakeVisible (followButton);
    syncFollow();
}

void LivePageBase::syncFollow()
{
    if (followWindow == nullptr)
        return;
    const bool follow = processor.uiState.getProperty ("pitchFollow", true);
    if (follow != followWindow->isFollowing() || followButton.getText().isEmpty())
    {
        followWindow->setFollow (follow);
        followButton.setTextKey (follow ? "cb.follow.on" : "cb.follow.off");
        followButton.setLatched (follow);
        resized();
    }
}

Rectangle<int> LivePageBase::sceneArea() const
{
    return inner (sceneCard).withTrimmedTop (34);
}

void LivePageBase::resized()
{
    layoutContent();
}

void LivePageBase::paint (Graphics& g)
{
    for (auto r : { sceneCard, sideCard, cards[0], cards[1], cards[2] })
        if (! r.isEmpty())
            drawCard (g, r.toFloat());

    const auto title = inner (sceneCard).toFloat().withHeight (24.0f);
    g.setColour (colour::text);
    g.setFont (font (15.0f, Weight::bold));
    g.drawText (sceneTitle(), title, Justification::centredLeft, false);
    paintSceneChip (g, title);

    // nur echte Karten nummerieren (Frog: 2 Karten in 3 Spalten; sonst landete eine "3" außerhalb über der Szene)
    for (int i = firstCard; i < juce::jmin (3, firstCard + cardCount); ++i)
        if (! cards[i].isEmpty())
            drawCardHeader (g, inner (cards[i]).toFloat(), i - firstCard + 1, cardTitle (i), style (animal).accent);
}

namespace
{
    Rectangle<float> chipRect (Rectangle<float> titleRow, const String& label, const String& value)
    {
        const float w = 20.0f + 12.0f + GlyphArrangement::getStringWidth (font (12.0f, Weight::semiBold), label)
                      + (value.isNotEmpty() ? 6.0f + GlyphArrangement::getStringWidth (numberFont (12.0f, Weight::bold), value) : 0.0f);
        return Rectangle<float> (titleRow.getRight() - w, titleRow.getY(), w, 24.0f);
    }

    void drawLabel (Graphics& g, Rectangle<int> r, const String& key, float size = 12.0f, Colour c = colour::text)
    {
        g.setColour (c);
        g.setFont (font (size, Weight::bold));
        g.drawText (pb::tr (key), r, Justification::centredLeft, false);
    }

    void setParam (HummingbirdProcessor& p, const char* id, float value)
    {
        if (auto* param = p.params.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (value));
            param->endChangeGesture();
        }
    }

    String octaveText (int v) { return v == 0 ? String::fromUTF8 ("\xc2\xb1" "0") : signedText (v, 0); }
}

//==============================================================================
KeyCardContent::KeyCardContent (AudioProcessorValueTreeState& params, Animal a)
{
    for (auto* c : std::initializer_list<Clickable*> { &snap, &root, &scale })
        c->setAnimal (a);
    retune.setAnimal (a);
    snap.attach (*params.getParameter ("keyOn"));
    snap.setTooltipKey ("cb.key.snap.tip");
    root.attach (params);
    scale.attach (params);
    retuneAttachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (params, "retune", retune);
    retune.setTooltip (pb::tr ("cb.retune.tip"));
    retune.onValueChange = [this] { repaint(); };
    for (Component* c : std::initializer_list<Component*> { &snap, &root, &scale, &retune })
        addAndMakeVisible (c);
}

void KeyCardContent::resized()
{
    auto b = getLocalBounds();
    snap.setBounds (b.removeFromTop (24));
    b.removeFromTop (10);
    auto fields = b.removeFromTop (48);
    const int fw = (fields.getWidth() - 8) * 10 / 24;
    root.setBounds (fields.getX(), fields.getY() + 18, fw, 30);
    scale.setBounds (fields.getX() + fw + 8, fields.getY() + 18, fields.getWidth() - fw - 8, 30);
    b.removeFromTop (10);
    retune.setBounds (b.getX() + 58, b.getY(), b.getWidth() - 58 - 50, 24);
}

void KeyCardContent::paint (Graphics& g)
{
    auto b = getLocalBounds();
    b.removeFromTop (34);
    const int fw = (b.getWidth() - 8) * 10 / 24;
    drawLabel (g, Rectangle<int> (b.getX(), b.getY(), fw, 16), "cb.key.root", 11.5f, colour::muted);
    drawLabel (g, Rectangle<int> (b.getX() + fw + 8, b.getY(), 120, 16), "cb.key.scale", 11.5f, colour::muted);
    b.removeFromTop (58);
    g.setColour (colour::text);
    g.setFont (font (12.0f, Weight::bold));
    g.drawText ("Retune", b.withHeight (24).withWidth (58), Justification::centredLeft, false);
    g.setFont (numberFont (12.5f, Weight::bold));
    g.drawText (String (roundToInt (retune.getValue())) + " ms", b.withHeight (24).removeFromRight (50), Justification::centredRight, false);
}

//==============================================================================
HummingbirdLive::HummingbirdLive (HummingbirdProcessor& p) : LivePageBase (p, Animal::hummingbird)
{
    auto& params = processor.params;
    addAndMakeVisible (scene);
    addFollowButton (scene.pitchWindow());
    addAndMakeVisible (react);
    react.setAnimal (Animal::hummingbird);
    react.setStyle (8.0f, 3.0f, 12.0f);
    react.setTooltipKey ("cb.react.tip.bird");
    reactAttachment = std::make_unique<ParameterAttachment> (*params.getParameter ("chordReact"),
                                                             [this] (float v) { react.setSelected (roundToInt (v)); });
    react.onChange = [this] (int i) { reactAttachment->setValueAsCompleteGesture ((float) i); };
    reactAttachment->sendInitialUpdate();
    liveKey.attach (*params.getParameter ("live"));
    addAndMakeVisible (liveKey);


    octave.attach (*params.getParameter ("octave"), -3, 3, octaveText);
    dynamic.attach (*params.getParameter ("dynamic"));
    bend.attach (*params.getParameter ("bend"));
    for (Component* c : std::initializer_list<Component*> { &keyCard, &octave, &dynamic, &bend })
        addAndMakeVisible (c);
}

String HummingbirdLive::sceneTitle() const        { return pb::tr ("cb.scene.flight"); }
String HummingbirdLive::cardTitle (int i) const   { return pb::tr (i == 0 ? "cb.card.mic" : i == 1 ? "cb.card.key" : "cb.card.sound"); }

void HummingbirdLive::paintSceneChip (Graphics& g, Rectangle<float> row)
{
    const auto label = pb::tr ("cb.latency"), value = String (latencyMs) + " ms";
    drawChip (g, chipRect (row, label, value), style (animal).accent, label, value);
}

void HummingbirdLive::layoutContent()
{
    // gleiches Grundraster wie Bee: rechter Rahmen über die volle Höhe, unten ① Tonart und ② Klang
    layout (176, 1, 2, true);   // Mikro steckt im Mikro-Popover der Kopfzeile
    scene.setBounds (sceneArea());
    auto side = inner (sideCard);
    liveKey.setBounds (side.removeFromTop (56));
    keyCard.setBounds (cardBody (1));

    auto b2 = cardBody (2);
    octave.setBounds (b2.getX() + 68, b2.getY(), 140, 30);
    b2.removeFromTop (42);
    dynamic.setBounds (b2.removeFromTop (24).withWidth (200));
    b2.removeFromTop (12);
    bend.setBounds (b2.removeFromTop (24).withWidth (200));

    // Reaktion beim Gleiten: unten im rechten Rahmen (gleiche Einstellung wie bei Bee)
    react.setBounds (inner (sideCard).removeFromBottom (30).withTrimmedLeft (78));
}

void HummingbirdLive::paint (Graphics& g)
{
    LivePageBase::paint (g);
    const auto& st = style (animal);

    drawLabel (g, cardBody (2).withHeight (30).withWidth (64), "cb.sound.octave");
    {
        const auto row = inner (sideCard).removeFromBottom (30);
        g.setColour (colour::cardBorder);
        g.fillRect (row.getX(), row.getY() - 14, row.getWidth(), 1);
        drawLabel (g, row.withWidth (76), "cb.bee.react");
    }

    // rechte Spalte: große Note, Tonart, Stimmzeiger
    auto side = inner (sideCard).withTrimmedTop (56).toFloat();
    const float mid = side.getCentreY();
    const bool voiced = shownNote >= 0;
    g.setColour (voiced ? colour::text : colour::ledOff);
    g.setFont (font (64.0f, Weight::extraBold).withExtraKerningFactor (-0.03f));
    g.drawText (voiced ? noteName (shownNote) : String::fromUTF8 ("\xe2\x80\x93"), side.withY (mid - 70.0f).withHeight (70.0f), Justification::centred, false);
    g.setColour (colour::muted);
    g.setFont (font (12.5f, Weight::semiBold));
    g.drawText (keyName (processor.getKeyRoot(), processor.getKeyScale()), side.withY (mid + 4.0f).withHeight (18.0f), Justification::centred, false);

    const auto tuner = Rectangle<float> (side.getX(), mid + 28.0f, side.getWidth(), 30.0f);
    g.setColour (colour::track);
    g.fillRoundedRectangle (tuner, 8.0f);
    g.setColour (st.accent);
    g.fillRect (tuner.getCentreX() - 1.0f, tuner.getY() + 5.0f, 2.0f, tuner.getHeight() - 10.0f);
    g.setColour (colour::ledOff);
    for (float q : { 0.25f, 0.75f })
        g.fillRect (tuner.getX() + tuner.getWidth() * q, tuner.getY() + 11.0f, 1.0f, tuner.getHeight() - 22.0f);
    const float c = jlimit (-50.0f, 50.0f, shownCents);
    const auto marker = Rectangle<float> (6.0f, tuner.getHeight() - 12.0f).withCentre ({ tuner.getCentreX() + tuner.getWidth() * 0.5f * c / 50.0f, tuner.getCentreY() });
    g.setColour ((std::abs (c) < 6.0f ? st.accent : colour::hihat).withAlpha (voiced ? 1.0f : 0.3f));
    g.fillRoundedRectangle (marker, 3.0f);

    g.setColour (colour::muted);
    g.setFont (font (11.0f, Weight::semiBold));
    const auto labels = tuner.translated (0.0f, 35.0f).withHeight (16.0f);
    g.drawText (String::fromUTF8 ("\xe2\x99\xad"), labels, Justification::centredLeft, false);
    g.drawText (String::fromUTF8 ("\xe2\x99\xaf"), labels, Justification::centredRight, false);
    g.setFont (numberFont (11.0f, Weight::semiBold));
    g.drawText (voiced ? signedText (roundToInt (c), 0) + " ct" : String::fromUTF8 ("\xe2\x80\x93 ct"), labels, Justification::centred, false);
}

namespace
{
    /** Nur Bilder (HB_DEMO_NOTE): Demo-Stimme verschieben, damit der gesungene Ton bei dieser Note liegt. */
    int demoShift (int demoNote)
    {
        const auto v = SystemStats::getEnvironmentVariable ("HB_DEMO_NOTE", {});
        return v.isEmpty() ? 0 : v.getIntValue() - demoNote;
    }
}

void HummingbirdLive::tick (double t)
{
    syncFollow();
    auto& live = processor.getLiveEngine();
    const float f = demo ? 392.0f : live.displayFrequency.load();
    const bool voiced = f > 0.0f;
    int note = -1;
    if (demo)
    {
        const int shift = demoShift (67);
        note = 67 + shift;
        scene.pitchWindow().jumpTo ((float) note - 4.0f);   // Bild: Bereich steht schon beim gesungenen Ton
        cents = -7.0f;
        shownCents = -7.0f;
        latencyMs = 22;
        for (int i = 0; i < 40; ++i)   // Spur wie im Entwurf: eine kleine Treppe aufwärts
        {
            scene.setKey (processor.getKeyRoot(), processor.getKeyScale());
            scene.setNote ((i < 10 ? 60 : i < 18 ? 62 : i < 30 ? 64 : 67) + shift);
            scene.tick (demoClock += 0.1);   // Demo-Zeit läuft nur vorwärts
        }
        scene.setNote (note);
        scene.tick (demoClock += 0.1);
        shownNote = note;
        repaint();
        return;
    }
    if (voiced)
    {
        const float midi = hb::frequencyToMidi (f);
        const int nearest = roundToInt (midi);
        cents = (midi - (float) nearest) * 100.0f;
        const bool keyOn = processor.params.getRawParameterValue ("keyOn")->load() > 0.5f;
        note = keyOn ? hb::scales::snap (nearest, processor.getKeyRoot(), processor.getKeyScale()) : nearest;
        note += 12 * (int) std::lround (processor.params.getRawParameterValue ("octave")->load());
    }
    shownCents += (cents - shownCents) * 0.25f;

    scene.setKey (processor.getKeyRoot(), processor.getKeyScale());
    // Kolibri und Notenbalken folgen der ausgegebenen Note (beim Gleiten erst nach der Landung), nicht jedem
    // Zwischenton; ohne Live (Schalter aus) zeigen sie die gesungene Note
    scene.setNote (liveKey.isOn() ? processor.getChordEngine().outputMelody.load() : note);
    scene.tick (t);

    latencyMs = roundToInt (live.getEstimatedLatencySeconds() * 1000.0);

    shownNote = note;
    repaint (sideCard);
    repaint (cards[0]);
    repaint (inner (sceneCard).withHeight (24));
    repaint (cards[1]);
}

//==============================================================================
namespace
{
    const char* voicingKeys[3] = { "cb.bee.voicing.top", "cb.bee.voicing.close", "cb.bee.voicing.open" };
}

BeeLive::BeeLive (HummingbirdProcessor& p) : LivePageBase (p, Animal::bee)
{
    auto& params = processor.params;
    addAndMakeVisible (scene);
    addFollowButton (scene.pitchWindow());
    liveKey.ledColour = style (Animal::bee).accent;
    liveKey.attach (*params.getParameter ("chords"));
    liveKey.setTooltipKey ("cb.bee.live.tip");

    for (auto* c : std::initializer_list<Component*> { &liveKey, &paletteMode, &keyCard, &notes, &voicingPrev, &voicingNext,
                                                        &octave, &bass, &melody })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Clickable*> { &liveKey, &paletteMode, &notes, &voicingPrev, &voicingNext, &bass, &melody })
        c->setAnimal (Animal::bee);

    paletteMode.setStyle (8.0f, 3.0f, 12.5f);
    paletteMode.onChange = [this] (int) { repaint(); };

    notes.setStyle (8.0f, 3.0f, 12.5f);
    typeAttachment = std::make_unique<ParameterAttachment> (*params.getParameter ("chordType"), [this] (float v)
    {
        notes.setSelected (roundToInt (v) == hb::chords::diatonicSeventh ? 1 : 0);
    });
    typeAttachment->sendInitialUpdate();
    notes.onChange = [this] (int i) { processor.setChordsFour (i == 1); };
    notes.setTooltipKey ("cb.bee.notes.tip");

    voicingAttachment = std::make_unique<ParameterAttachment> (*params.getParameter ("voicing"), [this] (float) { repaint(); });
    for (auto* b : { &voicingPrev, &voicingNext })
    {
        b->setStyle (Button::Style::ghost);
        b->setIcon (b == &voicingPrev ? Icon::chevronLeft : Icon::chevronRight, colour::muted, 14.0f);
    }
    voicingPrev.onClick = [this] { stepVoicing (-1); };
    voicingNext.onClick = [this] { stepVoicing (1); };
    voicingPrev.setTooltipKey ("cb.bee.voicing.tip");
    voicingNext.setTooltipKey ("cb.bee.voicing.tip");

    octave.attach (*params.getParameter ("chordOctave"), -2, 1, octaveText);
    bass.attach (*params.getParameter ("chordBass"));
    melody.attach (*params.getParameter ("melody"));
    addAndMakeVisible (react);
    react.setAnimal (Animal::bee);
    react.setStyle (8.0f, 3.0f, 12.0f);
    react.setTooltipKey ("cb.bee.react.tip");
    reactAttachment = std::make_unique<ParameterAttachment> (*params.getParameter ("chordReact"),
                                                             [this] (float v) { react.setSelected (roundToInt (v)); });
    react.onChange = [this] (int i) { reactAttachment->setValueAsCompleteGesture ((float) i); };
    reactAttachment->sendInitialUpdate();
    melody.setTooltipKey ("cb.bee.melody.tip");

    const auto chords = processor.degreeChordsForKey();
    chordRoot = chords[0].root;
    chordType = chords[0].triad;
}

void BeeLive::stepVoicing (int delta)
{
    const int v = roundToInt (processor.params.getRawParameterValue ("voicing")->load());
    voicingAttachment->setValueAsCompleteGesture ((float) ((v + delta + 3) % 3));
}

String BeeLive::sceneTitle() const        { return pb::tr ("cb.scene.swarm"); }
String BeeLive::cardTitle (int i) const   { return pb::tr (i == 0 ? "cb.card.key" : "cb.card.chord"); }

void BeeLive::paintSceneChip (Graphics& g, Rectangle<float> row)
{
    const int q = hb::harmony::qualityOf (chordType);
    const auto label = pb::tr (q == 0 ? "cb.quality.major" : q == 1 ? "cb.quality.minor" : "cb.quality.dim");
    auto r = chipRect (row, label, {});
    g.setColour (colour::track);
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (qualityStyle (q).c);
    g.fillEllipse (Rectangle<float> (8.0f, 8.0f).withCentre ({ r.getX() + 14.0f, r.getCentreY() }));
    g.setColour (colour::muted);
    g.setFont (font (12.0f, Weight::bold));
    g.drawText (label, r.withTrimmedLeft (24.0f), Justification::centredLeft, false);
}

// Rechter Rahmen (volle Höhe): Live | Akkord-Box | Tonart/Alle | Palette | Klang (Bass, Melodie)
namespace { constexpr int beeSoundHeight = 116, beeSungHeight = 78; }

Rectangle<int> BeeLive::soundArea() const
{
    return inner (sideCard).removeFromBottom (beeSoundHeight);
}

Rectangle<int> BeeLive::chordBox() const
{
    auto side = inner (sideCard);
    side.removeFromTop (48 + 8);
    side.removeFromBottom (beeSoundHeight + 94 + 8 + 34 + 8 + beeSungHeight);
    return side;
}

Rectangle<int> BeeLive::sungArea() const
{
    const auto box = chordBox();
    return { box.getX(), box.getBottom(), box.getWidth(), beeSungHeight };
}

Rectangle<int> BeeLive::paletteArea() const
{
    auto side = inner (sideCard);
    side.removeFromBottom (beeSoundHeight);
    return side.removeFromBottom (94);
}

Rectangle<float> BeeLive::paletteCell (int i) const
{
    const auto a = paletteArea().toFloat();
    if (paletteMode.getSelected() == 0)
    {
        const float w = (a.getWidth() - 18.0f) / 4.0f;
        return { a.getX() + (float) (i % 4) * (w + 6.0f), a.getY() + (float) (i / 4) * 50.0f, w, 44.0f };
    }
    if (i < 12)
    {
        const float w = (a.getWidth() - 25.0f) / 6.0f;
        return { a.getX() + (float) (i % 6) * (w + 5.0f), a.getY() + (float) (i / 6) * 32.0f, w, 28.0f };
    }
    // 12 = Typ zurück, 13 = Typ vor
    const auto row = Rectangle<float> (a.getX(), a.getY() + 64.0f, a.getWidth(), 30.0f);
    return i == 12 ? row.withWidth (30.0f) : row.withX (row.getRight() - 30.0f).withWidth (30.0f);
}

int BeeLive::paletteCellAt (Point<float> p) const
{
    const int n = paletteMode.getSelected() == 0 ? 7 : 14;
    for (int i = 0; i < n; ++i)
        if (paletteCell (i).contains (p))
            return i;
    return -1;
}

void BeeLive::pickPalette (int rootPc, int type)
{
    auto& engine = processor.getChordEngine();
    const int current = engine.getPaletteChord();
    if (current == rootPc * 32 + type)
        engine.setPaletteChord (-1, 0);   // noch einmal: loslassen
    else
        engine.setPaletteChord (rootPc, type);
    repaint();
}

void BeeLive::mouseMove (const MouseEvent& e)
{
    const int c = paletteCellAt (e.position);
    if (c != hoverCell) { hoverCell = c; repaint (sideCard); }
    setMouseCursor (c >= 0 ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor);
}

void BeeLive::mouseUp (const MouseEvent& e)
{
    const int c = paletteCellAt (e.position);
    if (c < 0)
        return;
    const bool four = processor.getChordsFour();
    if (paletteMode.getSelected() == 0)
    {
        const auto chords = processor.degreeChordsForKey();
        pickPalette (chords[(size_t) c].root, four ? chords[(size_t) c].seventh : chords[(size_t) c].triad);
    }
    else if (c < 12)
    {
        freeRoot = c;
        pickPalette (freeRoot, freeType);
    }
    else
    {
        freeType = (freeType + (c == 12 ? 11 : 1)) % 12;
        if (processor.getChordEngine().getPaletteChord() >= 0)
            processor.getChordEngine().setPaletteChord (freeRoot, freeType);
        repaint();
    }
}

void BeeLive::layoutContent()
{
    // gleiches Grundraster wie Hummingbird: rechter Rahmen über die volle Höhe, unten ① Tonart und ② Akkord
    layout (176, 0, 2, true);
    scene.setBounds (sceneArea());
    auto side = inner (sideCard);
    liveKey.setBounds (side.removeFromTop (48));
    side.removeFromBottom (beeSoundHeight + 94 + 8);
    paletteMode.setBounds (side.removeFromBottom (34));
    keyCard.setBounds (cardBody (0));

    auto b1 = cardBody (1);
    notes.setBounds (b1.removeFromTop (34).withTrimmedLeft (62));
    b1.removeFromTop (10);
    auto row = b1.removeFromTop (30).withTrimmedLeft (62);
    voicingPrev.setBounds (row.removeFromLeft (30));
    voicingNext.setBounds (row.removeFromRight (30));
    b1.removeFromTop (10);
    octave.setBounds (b1.removeFromTop (30).withTrimmedLeft (62).withWidth (140));

    // Klang unten im rechten Rahmen: Trennlinie, Titel, Bass und Melodie nebeneinander
    auto sound = soundArea().withTrimmedTop (14 + 26);
    const int half = sound.getWidth() / 2;
    bass.setBounds (sound.removeFromLeft (half).withHeight (24));
    melody.setBounds (sound.withHeight (24));
    react.setBounds (soundArea().withTrimmedTop (14 + 26 + 24 + 12).withHeight (30).withTrimmedLeft (78));
}

void BeeLive::paint (Graphics& g)
{
    LivePageBase::paint (g);

    // gesungene Note unter dem Akkord (Stil wie die große Note bei Hummingbird, bei Stille gedimmt)
    {
        auto area = sungArea().toFloat();
        const bool voiced = (liveKey.isOn() || demo) && currentSung >= 0;
        g.setColour (voiced ? colour::text : colour::ledOff);
        g.setFont (font (44.0f, Weight::extraBold).withExtraKerningFactor (-0.03f));
        g.drawText (voiced ? noteName (currentSung) : String::fromUTF8 ("\xe2\x80\x93"), area.withTrimmedBottom (20.0f), Justification::centred, false);
        g.setColour (colour::muted);
        g.setFont (font (12.0f, Weight::semiBold));
        g.drawText (pb::tr ("cb.bee.sung"), area.removeFromBottom (20.0f), Justification::centredTop, false);
    }

    // Klang im rechten Rahmen
    {
        const auto sound = soundArea();
        g.setColour (colour::cardBorder);
        g.fillRect (sound.getX(), sound.getY() + 6, sound.getWidth(), 1);
        g.setColour (colour::text);
        g.setFont (font (14.0f, Weight::bold));
        g.drawText (pb::tr ("cb.card.sound"), sound.withTrimmedTop (14).withHeight (22), Justification::centredLeft, false);
        drawLabel (g, sound.withTrimmedTop (14 + 26 + 24 + 12).withHeight (30).withWidth (76), "cb.bee.react");
    }

    // Karte Akkord: Labels
    {
        auto b1 = cardBody (1);
        drawLabel (g, b1.removeFromTop (34).withWidth (60), "cb.bee.notes");
        b1.removeFromTop (10);
        auto row = b1.removeFromTop (30);
        drawLabel (g, row.withWidth (60), "cb.bee.voicing");
        const auto field = row.withTrimmedLeft (62 + 34).withTrimmedRight (34).toFloat();
        g.setColour (colour::field);
        g.fillRoundedRectangle (field, 7.0f);
        g.setColour (colour::text);
        g.setFont (font (13.0f, Weight::bold));
        g.drawText (pb::tr (voicingKeys[jlimit (0, 2, roundToInt (processor.params.getRawParameterValue ("voicing")->load()))]),
                    field, Justification::centred, false);
        b1.removeFromTop (10);
        drawLabel (g, b1.removeFromTop (30).withWidth (60), "cb.sound.octave");
    }

    // Akkord-Box (dunkel)
    const auto box = chordBox().toFloat();
    g.setColour (colour::ink);
    g.fillRoundedRectangle (box, 12.0f);
    const int q = hb::harmony::qualityOf (chordType);
    const auto& qs = qualityStyle (q);
    auto content = box.reduced (14.0f, 0.0f);
    const float top = box.getCentreY() - 40.0f;
    g.setColour (Colours::white.withAlpha (0.6f));
    g.setFont (font (11.0f, Weight::bold).withExtraKerningFactor (0.12f));
    g.drawText (pb::tr ("cb.bee.chordCap"), content.withY (top).withHeight (14.0f), Justification::centredLeft, false);

    String degree = pb::tr ("cb.bee.free");
    const auto chords = processor.degreeChordsForKey();
    for (const auto& c : chords)
        if (c.root == chordRoot && (c.triad == chordType || c.seventh == chordType))
            degree = hb::harmony::degreeLabel (c.degree, c.triad);
    g.drawText (degree, content.withY (top).withHeight (14.0f), Justification::centredRight, false);

    g.setColour (qs.light);
    g.setFont (font (40.0f, Weight::extraBold).withExtraKerningFactor (-0.02f));
    g.drawText (chordName (chordRoot, chordType), content.withY (top + 14.0f).withHeight (44.0f), Justification::centredLeft, false);

    float x = content.getX();
    const auto& ti = hb::harmony::type (jlimit (0, 11, chordType));
    for (int k = 0; k < ti.count; ++k)
    {
        const auto name = pitchClassName (chordRoot + ti.iv[(size_t) k]);
        const float w = GlyphArrangement::getStringWidth (font (12.0f, Weight::bold), name) + 18.0f;
        const auto pill = Rectangle<float> (x, top + 62.0f, w, 20.0f);
        g.setColour (k == 3 ? colour::bumblebee : qs.c);
        g.fillRoundedRectangle (pill, 10.0f);
        g.setColour (colour::ink);   // dunkle Schrift auf der farbigen Pille, in beiden Modi
        g.setFont (font (12.0f, Weight::bold));
        g.drawText (name, pill, Justification::centred, false);
        x += w + 6.0f;
    }

    // Palette
    const int palette = processor.getChordEngine().getPaletteChord();
    const bool four = processor.getChordsFour();
    if (paletteMode.getSelected() == 0)
    {
        for (int i = 0; i < 7; ++i)
        {
            const auto& c = chords[(size_t) i];
            const int t = four ? c.seventh : c.triad;
            const auto r = paletteCell (i);
            const bool active = palette == c.root * 32 + t || (palette < 0 && c.root == chordRoot && t == chordType);
            const auto& cs = qualityStyle (hb::harmony::qualityOf (t));
            if (active)
            {
                g.setColour (cs.c.withAlpha (0.33f));
                g.fillRoundedRectangle (r.expanded (2.0f), 9.0f);
                g.setColour (cs.light);
                g.fillRoundedRectangle (r, 8.0f);
                g.setColour (cs.c);
                g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
            }
            else
                drawKey (g, r, i == hoverCell, false);
            g.setColour (active ? colour::ink : colour::muted);   // aktiv: helle Qualitätsfarbe, dunkle Schrift
            g.setFont (font (10.0f, Weight::bold));
            g.drawText (hb::harmony::degreeLabel (i, c.triad), r.withHeight (r.getHeight() * 0.5f).translated (0.0f, 3.0f), Justification::centred, false);
            g.setColour (active ? colour::ink : colour::text);
            g.setFont (font (13.0f, Weight::bold));
            g.drawText (chordName (c.root, t), r.withTrimmedTop (r.getHeight() * 0.45f).translated (0.0f, -3.0f), Justification::centred, false);
        }
    }
    else
    {
        for (int i = 0; i < 12; ++i)
        {
            const auto r = paletteCell (i);
            const bool active = palette == i * 32 + freeType;
            if (active || i == freeRoot)
            {
                g.setColour (colour::selectedBee);
                g.fillRoundedRectangle (r, 8.0f);
                g.setColour (theme::pick (Colour (0xfff2d27a), Colour (0xff8a7330)));
                g.drawRoundedRectangle (r.reduced (0.5f), 7.5f, 1.0f);
            }
            else
                drawKey (g, r, i == hoverCell, false);
            g.setColour (colour::text);
            g.setFont (font (12.0f, Weight::bold));
            g.drawText (pitchClassName (i), r, Justification::centred, false);
        }
        const auto prev = paletteCell (12), next = paletteCell (13);
        drawIcon (g, Icon::chevronLeft, prev.withSizeKeepingCentre (14.0f, 14.0f), colour::muted);
        drawIcon (g, Icon::chevronRight, next.withSizeKeepingCentre (14.0f, 14.0f), colour::muted);
        const auto field = Rectangle<float> (prev.getRight() + 6.0f, prev.getY(), next.getX() - prev.getRight() - 12.0f, 30.0f);
        g.setColour (colour::field);
        g.fillRoundedRectangle (field, 7.0f);
        g.setColour (colour::text);
        g.setFont (font (13.0f, Weight::bold));
        g.drawText (chordTypeLabel (freeType), field, Justification::centred, false);
    }
}

void BeeLive::tick (double t)
{
    syncFollow();
    auto& engine = processor.getChordEngine();
    if (demo)
    {
        // kleine Folge F - G - Am, damit die abgelegten Notenblöcke zu sehen sind
        scene.setActive (true);
        scene.setSounding (true);
        scene.setKey (processor.getKeyRoot(), processor.getKeyScale());
        const int shift = 12 * (int) std::lround (demoShift (76) / 12.0);   // ganze Oktaven: Akkorde bleiben dieselben
        scene.pitchWindow().jumpTo (72.0f + (float) shift);
        std::vector<std::vector<int>> demoChords { { 60, 65, 69 }, { 62, 67, 71 }, { 64, 69, 72 } };
        for (auto& c : demoChords)
            for (auto& n : c)
                n += shift;
        for (int k = 0; k <= 60; ++k)
        {
            const auto& c = demoChords[(size_t) jmin (2, k / 20)];
            scene.setChord (c, k / 20 >= 2 ? 1 : 0, 33);
            scene.tick (t + k * 0.1);
        }
        chordRoot = 9;
        chordType = 1;
        tones = demoChords[2];
        sungNote = currentSung = 76 + shift;
        scene.setSungNote (76 + shift);
        scene.tick (t + 6.15);
        repaint();
        return;
    }
    const int count = engine.displayCount.load();
    scene.setSounding (count > 0);
    if (count > 0 && engine.displayRoot.load() >= 0)
    {
        chordRoot = ((engine.displayRoot.load() % 12) + 12) % 12;
        chordType = jlimit (0, hb::chords::numQualities - 1, engine.displayQuality.load());
        std::vector<int> now;
        const bool bassOn = processor.params.getRawParameterValue ("chordBass")->load() > 0.5f;
        for (int i = 0; i < count; ++i)
            now.push_back (engine.displayNotes[(size_t) i].load());
        std::sort (now.begin(), now.end());
        if (bassOn && now.size() > 2)
            now.erase (now.begin());   // der Bass fliegt als Hummel unten
        if (now.size() > 4)
            now.erase (now.begin(), now.begin() + (long) (now.size() - 4));
        tones = now;
    }
    if (tones.empty())
    {
        int v[4] = {};
        const int n = hb::harmony::voiceFree (chordRoot, jlimit (0, 11, chordType), v);
        tones.assign (v, v + n);
        std::sort (tones.begin(), tones.end());
    }

    const bool bassOn = processor.params.getRawParameterValue ("chordBass")->load() > 0.5f;
    scene.setKey (processor.getKeyRoot(), processor.getKeyScale());
    scene.setActive (liveKey.isOn() || engine.getPaletteChord() >= 0);
    scene.setChord (tones, hb::harmony::qualityOf (chordType), bassOn ? 36 + chordRoot : -1);
    const int sung = processor.getLiveEngine().displayNote.load();
    if (sung != currentSung)
    {
        currentSung = sung;
        repaint (sungArea());
    }
    if (sung >= 0)
        sungNote = sung;
    scene.setSungNote (liveKey.isOn() ? sungNote : -1);
    scene.tick (t);

    repaint (sideCard);
    repaint (inner (sceneCard).withHeight (24));
}

//==============================================================================
FrogLive::FrogLive (HummingbirdProcessor& p) : LivePageBase (p, Animal::frog)
{
    auto& params = processor.params;
    addAndMakeVisible (scene);
    addAndMakeVisible (pads);
    liveKey.attach (*params.getParameter ("live"));
    liveKey.setAnimal (Animal::frog);
    addAndMakeVisible (liveKey);


    const char* ids[3] = { "kickNote", "snareNote", "hatNote" };
    for (int i = 0; i < 3; ++i)
    {
        learn[i].setAnimal (Animal::frog);
        learn[i].setTooltipKey ("cb.frog.learn.tip");
        learn[i].onClick = [this, i] { startLearning (learning == i ? -1 : i); };
        learn[i].overlay = [this, i] (Graphics& g, Rectangle<float> r)
        {
            static const char* names[3] = { "Kick", "Snare", "Hi-Hat" };
            const auto profile = processor.getBeatbox().getProfile();
            const bool active = learning == i;
            const int done = active ? jmin (4, processor.getBeatbox().learnedHits.load() - learnedAtStart) : jmin (4, profile.count[(size_t) i]);
            g.setColour (colour::text);
            g.setFont (font (13.0f, Weight::bold));
            g.drawText (names[i], r.withTrimmedTop (10.0f).withHeight (18.0f), Justification::centred, false);
            for (int k = 0; k < 4; ++k)
            {
                g.setColour (k < done ? style (Animal::frog).accent : colour::keyBorder);
                g.fillEllipse (Rectangle<float> (8.0f, 8.0f).withCentre ({ r.getCentreX() - 15.0f + (float) k * 10.0f, r.getY() + 39.0f }));
            }
        };
        addAndMakeVisible (learn[i]);
        notes[i].setValueWidth (76.0f);
        notes[i].attach (*params.getParameter (ids[i]), 0, 127, [] (int n) { return String (n) + String::fromUTF8 (" \xc2\xb7 ") + noteName (n); });
        addAndMakeVisible (notes[i]);
    }

    pads.onPadPressed = [this] (int i)
    {
        const char* id[3] = { "kickNote", "snareNote", "hatNote" };
        processor.playNotes (2, { (int) std::lround (processor.params.getRawParameterValue (id[i])->load()) }, 110, 0.2);
        scene.hit (i, 0.85f);
    };
    lastHit = processor.getBeatbox().hitCounter.load();
}

String FrogLive::sceneTitle() const        { return pb::tr ("cb.scene.band"); }
String FrogLive::cardTitle (int i) const   { return pb::tr (i == 0 ? "cb.card.mic" : i == 1 ? "cb.card.learn" : "cb.card.notes"); }

void FrogLive::paintSceneChip (Graphics& g, Rectangle<float> row)
{
    const auto label = pb::tr ("cb.latency");
    const auto value = String (roundToInt (processor.getBeatbox().getLatencySeconds() * 1000.0) + 2) + " ms";
    drawChip (g, chipRect (row, label, value), style (animal).accent, label, value);
}

void FrogLive::startLearning (int sound)
{
    auto& beat = processor.getBeatbox();
    if (sound >= 0)
    {
        // neu einlernen: altes Beispiel dieses Lauts verwerfen
        auto profile = beat.getProfile();
        profile.count[(size_t) sound] = 0;
        profile.centre[(size_t) sound] = {};
        beat.setProfile (profile);
        if (auto* live = processor.params.getParameter ("live"); live != nullptr && live->getValue() < 0.5f)
            live->setValueNotifyingHost (1.0f);   // Einlernen braucht laufende Erkennung
    }
    learning = sound;
    learnedAtStart = beat.learnedHits;
    learnStarted = now;
    beat.setLearning (sound);
    repaint();
}

void FrogLive::layoutContent()
{
    layout (157, 1);   // Mikro (Empfindlichkeit, Dynamik) steckt im Mikro-Popover der Kopfzeile
    scene.setBounds (sceneArea());
    auto side = inner (sideCard);
    liveKey.setBounds (side.removeFromTop (56));
    side.removeFromTop (10);
    pads.setBounds (side.expanded (10));


    auto b1 = cardBody (1);
    const int w = (b1.getWidth() - 12) / 3;
    for (int i = 0; i < 3; ++i)
        learn[i].setBounds (b1.getX() + i * (w + 6), b1.getY(), w, 58);

    auto b2 = cardBody (2).translated (0, -4);
    for (int i = 0; i < 3; ++i)
        notes[i].setBounds (b2.getRight() - 140, b2.getY() + i * 36, 140, 30);
}

void FrogLive::paint (Graphics& g)
{
    LivePageBase::paint (g);
    const char* names[3] = { "Kick", "Snare", "Hi-Hat" };
    const Colour colours[3] = { colour::kick, colour::snare, colour::hihat };

    auto b2 = cardBody (2).translated (0, -4);
    for (int i = 0; i < 3; ++i)
    {
        const auto row = Rectangle<float> ((float) b2.getX(), (float) b2.getY() + (float) i * 36.0f, 120.0f, 30.0f);
        g.setColour (colours[i]);
        g.fillEllipse (Rectangle<float> (8.0f, 8.0f).withCentre ({ row.getX() + 4.0f, row.getCentreY() }));
        g.setColour (colour::text);
        g.setFont (font (13.0f, Weight::bold));
        g.drawText (names[i], row.withTrimmedLeft (17.0f), Justification::centredLeft, false);
    }
}

void FrogLive::tick (double t)
{
    now = t;
    if (demo)
    {
        scene.hit (0, 1.0f);
        scene.hit (2, 0.8f);
        pads.hit (0, 1.0f);
        pads.hit (2, 0.8f);
        for (double dt : { 0.0, 0.06, 0.12 })
        {
            scene.tick (t + dt);
            pads.tick (t + dt);
        }
        return;
    }
    auto& beat = processor.getBeatbox();
    const int counter = beat.hitCounter.load();
    if (counter != lastHit)
    {
        lastHit = counter;
        const int sound = beat.lastSound.load();
        if (sound >= 0 && sound < 3)
        {
            scene.hit (sound, beat.lastVelocity.load());
            pads.hit (sound, beat.lastVelocity.load());
        }
        if (learning >= 0)
            for (auto& b : learn) b.repaint();
    }

    // Einlernen fertig (4 Beispiele) oder nach 20 s abbrechen
    if (learning >= 0 && (beat.learnedHits - learnedAtStart >= 4 || t - learnStarted > 20.0))
    {
        processor.storeBeatboxProfile();
        startLearning (-1);
    }
    for (int i = 0; i < 3; ++i)
        learn[i].setLatched (learning == i);

    auto& params = processor.params;
    pads.setNotes ((int) std::lround (params.getRawParameterValue ("kickNote")->load()),
                   (int) std::lround (params.getRawParameterValue ("snareNote")->load()),
                   (int) std::lround (params.getRawParameterValue ("hatNote")->load()));
    scene.setActive (liveKey.isOn());
    scene.tick (t);
    pads.tick (t);
}
}
