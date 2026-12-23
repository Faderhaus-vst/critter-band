#include "PluginEditor.h"
#include "App/AppServices.h"
#include "App/MidiSender.h"
#include "BinaryData.h"
#include "DesignSystem.h"

using namespace juce;
using namespace cb;

namespace
{
    PopupMenu::Options menuFor (Component& target)
    {
        return PopupMenu::Options().withTargetComponent (&target).withMinimumWidth (target.getWidth()).withStandardItemHeight (28);
    }

    /** Text und Farbe für den MIDI-Zustand. */
    struct MidiState { String text; Colour colour; bool problem = false; };

    MidiState describeMidi (hb::AppServices* s)
    {
        if (s == nullptr)
            return { pb::tr ("hb.midi.none"), colour::ledOff, false };
        const auto status = s->midiSender.getStatus();
        using State = hb::MidiSender::State;
        switch (status.state)
        {
            case State::open:        return { pb::tr ("hb.midi.open", status.name), colour::live, false };
            case State::opening:     return { pb::tr ("hb.midi.opening"), colour::hihat, false };
            case State::failed:      return { pb::tr ("hb.midi.failed", status.error), colour::record, true };
            case State::serviceHung: return { pb::tr ("hb.midi.hung"), colour::record, true };
            case State::off:
            default:                 return { pb::tr ("hb.midi.off"), colour::ledOff, true };
        }
    }
}

//==============================================================================
namespace cb
{
int AnimalTabs::preferredWidth()
{
    float w = 8.0f;
    for (int i = 0; i < numAnimals; ++i)
        w += 12.0f + 20.0f + 7.0f + GlyphArrangement::getStringWidth (font (13.0f, Weight::bold), style (i).nameKey) + 12.0f + (i > 0 ? 4.0f : 0.0f);
    return (int) std::ceil (w);
}

Rectangle<float> AnimalTabs::tab (int i) const
{
    float x = 4.0f;
    for (int k = 0; k < numAnimals; ++k)
    {
        const float w = 12.0f + 20.0f + 7.0f + GlyphArrangement::getStringWidth (font (13.0f, Weight::bold), style (k).nameKey) + 12.0f;
        if (k == i)
            return { x, 4.0f, w, 36.0f };
        x += w + 4.0f;
    }
    return {};
}

void AnimalTabs::mouseUp (const MouseEvent& e)
{
    down = false;
    for (int i = 0; i < numAnimals; ++i)
        if (tab (i).contains (e.position) && i != selected)
        {
            selected = i;
            repaint();
            if (onChange) onChange (i);
        }
}

int AnimalTabs::tabAt (Point<float> p) const
{
    for (int i = 0; i < numAnimals; ++i)
        if (tab (i).expanded (2.0f).contains (p))
            return i;
    return -1;
}

void AnimalTabs::mouseMove (const MouseEvent& e)
{
    int h = -1;
    for (int i = 0; i < numAnimals; ++i)
        if (tab (i).contains (e.position)) h = i;
    if (h != hoverTab) { hoverTab = h; repaint(); }
}

String AnimalTabs::getTooltip()
{
    static const char* tips[3] = { "cb.tab.hummingbird.tip", "cb.tab.bee.tip", "cb.tab.frog.tip" };
    return isPositiveAndBelow (hoverTab, 3) ? pb::tr (tips[hoverTab]) : String();
}

void AnimalTabs::paint (Graphics& g)
{
    g.setColour (colour::track);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 9.0f);
    for (int i = 0; i < numAnimals; ++i)
    {
        auto r = tab (i);
        const bool active = i == selected;
        if (active)
        {
            g.setColour (style (i).ink);
            g.fillRoundedRectangle (r, 7.0f);
        }
        else if (i == hoverTab)
        {
            g.setColour (colour::card.withAlpha (0.6f));
            g.fillRoundedRectangle (r, 7.0f);
        }
        if (i == dropHover && ! active)
        {
            // MIDI wird darübergezogen: zarter Tierton und gestrichelter Rahmen, gleich schaltet der Reiter um
            g.setColour (style (i).accent.withAlpha (0.16f));
            g.fillRoundedRectangle (r, 7.0f);
            Path outline, dashed;
            outline.addRoundedRectangle (r.reduced (1.0f), 6.5f);
            const float dashes[] = { 4.0f, 3.0f };
            PathStrokeType (1.5f).createDashedStroke (dashed, outline, dashes, 2);
            g.setColour (style (i).accent);
            g.fillPath (dashed);
        }
        r.removeFromLeft (12.0f);
        const auto icon = r.removeFromLeft (20.0f);
        if (i == 0)      drawHummingbirdIcon (g, icon.withSizeKeepingCentre (20.0f, 15.0f));
        else if (i == 1) drawBeeIcon (g, icon.withSizeKeepingCentre (18.0f, 18.0f));
        else             drawFrogIcon (g, icon.withSizeKeepingCentre (18.0f, 18.0f));
        r.removeFromLeft (7.0f);
        g.setColour (active ? Colours::white : colour::muted);
        g.setFont (font (13.0f, Weight::bold));
        g.drawText (style (i).nameKey, r, Justification::centredLeft, false);
    }
}

void InstrumentButton::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    drawKey (g, r.reduced (0.5f), hover, down);
    r = r.reduced (6.0f, 0.0f).withTrimmedRight (4.0f);
    const auto tile = r.removeFromLeft (28.0f).withSizeKeepingCentre (28.0f, 28.0f);
    g.setColour (colour::track);
    g.fillRoundedRectangle (tile, 7.0f);
    drawIcon (g, Icon::plug, tile.withSizeKeepingCentre (15.0f, 15.0f), colour::keyText);
    r.removeFromLeft (8.0f);
    drawChevron (g, r.removeFromRight (12.0f), colour::muted, open ? MathConstants<float>::pi : 0.0f);
    r.removeFromRight (6.0f);
    g.setColour (colour::text);
    g.setFont (font (12.5f, Weight::bold));
    g.drawText (title, r.withHeight (17.0f).withY (r.getCentreY() - 15.0f), Justification::centredLeft, true);
    g.setColour (colour::muted2);
    g.setFont (numberFont (10.5f, Weight::semiBold));
    g.drawText (sub, r.withHeight (14.0f).withY (r.getCentreY() + 1.0f), Justification::centredLeft, true);
}

//==============================================================================
/** Instrument-Popover (310 breit): Liste, Suche + Datei laden, Lautstärke. */
class InstrumentPopover : public PopoverPanel,
                          private Timer
{
public:
    InstrumentPopover (HummingbirdProcessor& p, int animalSlot, const StringArray& newOnes)
        : processor (p), slot (animalSlot), newlyFound (newOnes)
    {
        const auto a = (Animal) slot;
        scan.setAnimal (a);
        scan.setIcon (Icon::scan, colour::keyText, 14.0f);
        scan.onClick = [this] { if (! processor.getInstrumentHost().isScanning()) { if (onScan) onScan(); } };
        scan.setTooltipKey ("cb.inst.scan.tip");
        file.setAnimal (a);
        file.setIcon (Icon::file, colour::keyText, 14.0f);
        file.onClick = [this] { if (onFile) onFile(); };
        file.setTooltipKey ("hb.instruments.load");
        minus.setText (String::fromUTF8 ("\xe2\x88\x92"));
        plus.setText ("+");
        for (auto* b : { &minus, &plus })
        {
            b->setAnimal (a);
            b->setFontSize (16.0f);
        }
        minus.setTooltipKey ("cb.inst.quieter");
        plus.setTooltipKey ("cb.inst.louder");
        minus.onClick = [this] { setVolume (volume() - 1.5f); };
        plus.onClick = [this] { setVolume (volume() + 1.5f); };
        for (Component* c : std::initializer_list<Component*> { &scan, &file, &minus, &plus })
            addAndMakeVisible (c);
        setMouseCursor (MouseCursor::PointingHandCursor);
        layoutRows();
        startTimerHz (15);
    }

    std::function<void()> onScan, onFile;
    std::function<void (const PluginDescription*)> onChoose;

    void layoutRows()
    {
        rows = processor.getInstrumentHost().getInstruments();
        const int listH = 2 + 42 * (rows.size() + 1);
        setSize (310 + 2 * shadowMargin, 10 + 22 + 8 + listH + 8 + 34 + 8 + 5 + 8 + 18 + 8 + 30 + 10 + 2 * shadowMargin);
        resized();
        repaint();
    }

    void resized() override
    {
        auto c = panelArea().reduced (10.0f).toNearestInt();
        c.removeFromTop (22 + 8 + 2 + 42 * (rows.size() + 1) + 8);
        auto buttons = c.removeFromTop (34);
        file.setBounds (buttons.removeFromRight (124));
        buttons.removeFromRight (8);
        scan.setBounds (buttons);
        c.removeFromTop (8 + 5 + 8 + 18 + 8);
        auto vol = c.removeFromTop (30);
        minus.setBounds (vol.removeFromLeft (30));
        plus.setBounds (vol.removeFromRight (30));
        bars = vol.reduced (8, 0).withTrimmedTop (4).toFloat();
    }

    Rectangle<float> rowArea (int i) const
    {
        const auto c = panelArea().reduced (10.0f);
        return { c.getX(), c.getY() + 30.0f + 42.0f * (float) i, c.getWidth(), 40.0f };
    }

    Rectangle<float> windowIcon (int i) const { return rowArea (i).removeFromRight (34.0f).withSizeKeepingCentre (26.0f, 26.0f); }

    void paint (Graphics& g) override
    {
        PopoverPanel::paint (g);
        const auto c = panelArea().reduced (10.0f);
        const auto& st = style (slot);
        g.setColour (colour::muted);
        g.setFont (font (11.5f, Weight::bold));
        g.drawText (pb::tr ("cb.inst.title"), Rectangle<float> (c.getX() + 4.0f, c.getY() + 2.0f, 200.0f, 18.0f), Justification::centredLeft, false);

        const auto currentName = processor.hasInstrument (slot) ? processor.getInstrumentName (slot) : String();
        for (int i = 0; i <= rows.size(); ++i)
        {
            const auto r = rowArea (i);
            const bool active = i == 0 ? currentName.isEmpty() : rows[i - 1].name == currentName;
            if (active || i == hoverRow)
            {
                g.setColour (active ? st.soft : colour::keyHover);
                g.fillRoundedRectangle (r, 8.0f);
            }
            auto inner = r.reduced (10.0f, 0.0f);
            const auto dot = Rectangle<float> (10.0f, 10.0f).withCentre ({ inner.getX() + 5.0f, inner.getCentreY() });
            if (active)
            {
                g.setColour (st.ink);
                g.fillEllipse (dot);
            }
            else
            {
                g.setColour (colour::keyHoverBorder);
                g.drawEllipse (dot.reduced (1.0f), 2.0f);
            }
            inner.removeFromLeft (20.0f);

            const String name = i == 0 ? HummingbirdProcessor::builtInName (slot) : rows[i - 1].name;
            const String vendor = i == 0 ? pb::tr ("cb.inst.builtIn") : rows[i - 1].manufacturerName;
            if (active && i > 0)
            {
                drawIcon (g, Icon::window, windowIcon (i).withSizeKeepingCentre (15.0f, 15.0f),
                          processor.isInstrumentWindowOpen (slot) ? st.ink : colour::keyText);
                inner.removeFromRight (30.0f);
            }
            const auto vf = font (11.0f, Weight::semiBold);
            const float vw = jmin (120.0f, GlyphArrangement::getStringWidth (vf, vendor) + 2.0f);
            g.setColour (colour::muted);
            g.setFont (vf);
            g.drawText (vendor, inner.removeFromRight (vw), Justification::centredRight, true);
            if (i > 0 && newlyFound.contains (rows[i - 1].fileOrIdentifier))
            {
                const auto nf = font (10.5f, Weight::bold);
                const auto label = pb::tr ("cb.inst.new");
                const float bw = GlyphArrangement::getStringWidth (nf, label) + 14.0f;
                inner.removeFromRight (6.0f);
                const auto badge = inner.removeFromRight (bw).withSizeKeepingCentre (bw, 18.0f);
                g.setColour (colour::newBg);
                g.fillRoundedRectangle (badge, 9.0f);
                g.setColour (colour::newText);
                g.setFont (nf);
                g.drawText (label, badge, Justification::centred, false);
            }
            g.setColour (colour::text);
            g.setFont (font (13.0f, Weight::bold));
            g.drawText (name, inner.withTrimmedRight (6.0f), Justification::centredLeft, true);
        }

        // Lautstärke
        const float divY = (float) scan.getBottom() + 8.0f;
        g.setColour (colour::cardBorder);
        g.fillRect (c.getX(), divY, c.getWidth(), 1.0f);
        const auto head = Rectangle<float> (c.getX() + 4.0f, divY + 8.0f, c.getWidth() - 8.0f, 18.0f);
        g.setColour (colour::muted);
        g.setFont (font (11.5f, Weight::bold));
        g.drawText (pb::tr ("cb.inst.volume"), head, Justification::centredLeft, false);
        g.setColour (colour::text);
        g.setFont (numberFont (11.5f, Weight::bold));
        g.drawText (dbText (volume()), head, Justification::centredRight, false);

        const float v = volume();
        const float w = (bars.getWidth() - 2.0f * 15.0f) / 16.0f;
        for (int k = 0; k < 16; ++k)
        {
            const float db = std::round ((-36.0f + (float) k * 2.8f) * 2.0f) / 2.0f;
            const float h = 8.0f + (float) k;
            const auto bar = Rectangle<float> (bars.getX() + (float) k * (w + 2.0f), bars.getBottom() - h, w, h);
            g.setColour (db <= v + 0.01f ? st.ink : colour::volOff);
            g.fillRoundedRectangle (bar, 2.0f);
        }
    }

    void mouseMove (const MouseEvent& e) override
    {
        int h = -1;
        for (int i = 0; i <= rows.size(); ++i)
            if (rowArea (i).contains (e.position)) h = i;
        if (h != hoverRow) { hoverRow = h; repaint(); }
    }

    void mouseExit (const MouseEvent&) override { hoverRow = -1; repaint(); }

    void mouseUp (const MouseEvent& e) override
    {
        if (bars.expanded (0.0f, 6.0f).contains (e.position))
        {
            const float w = (bars.getWidth() - 30.0f) / 16.0f;
            const int k = jlimit (0, 15, (int) ((e.position.x - bars.getX()) / (w + 2.0f)));
            setVolume (std::round ((-36.0f + (float) k * 2.8f) * 2.0f) / 2.0f);
            return;
        }
        for (int i = 0; i <= rows.size(); ++i)
            if (rowArea (i).contains (e.position))
            {
                const auto currentName = processor.hasInstrument (slot) ? processor.getInstrumentName (slot) : String();
                if (i > 0 && rows[i - 1].name == currentName && windowIcon (i).expanded (4.0f).contains (e.position))
                {
                    if (processor.isInstrumentWindowOpen (slot)) processor.closeInstrumentWindow (slot);
                    else                                         processor.showInstrumentWindow (slot);
                    repaint();
                    return;
                }
                if (onChoose)
                    onChoose (i == 0 ? nullptr : &rows.getReference (i - 1));
                return;
            }
    }

private:
    float volume() const { return processor.params.getRawParameterValue (HummingbirdProcessor::volumeParamId (slot))->load(); }

    void setVolume (float db)
    {
        if (auto* p = processor.params.getParameter (HummingbirdProcessor::volumeParamId (slot)))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (jlimit (-36.0f, 6.0f, db)));
            p->endChangeGesture();
        }
        repaint();
    }

    void timerCallback() override
    {
        auto& host = processor.getInstrumentHost();
        const bool scanning = host.isScanning();
        scan.setText (scanning ? pb::tr ("cb.inst.scanning") : pb::tr ("cb.inst.scan"));
        scan.iconRotation = scanning ? scan.iconRotation + 0.5f : 0.0f;
        scan.repaint();
        if (! scanning && host.getInstruments().size() != rows.size())
            layoutRows();
    }

    HummingbirdProcessor& processor;
    int slot;
    StringArray newlyFound;
    Array<PluginDescription> rows;
    Button scan { "cb.inst.scan" }, file { "cb.inst.file" }, minus, plus;
    Rectangle<float> bars;
    int hoverRow = -1;
};

//==============================================================================
/** Einstellungen (320 breit): echte Einstellungen in Zeilen "Label | Auswahlfeld". */
class SettingsPopover : public PopoverPanel,
                        private Timer
{
public:
    SettingsPopover (HummingbirdProcessor& p, pb::PresetBar* presets, int animalIndex)
        : processor (p), services (hb::AppServices::get()), presetBar (presets), animal ((Animal) animalIndex)
    {
        for (auto* f : { &preset, &output, &input, &rate, &buffer, &midi, &chMelody, &chChords, &chDrums })
        {
            f->setAnimal (animal);
            addAndMakeVisible (*f);
        }
        preset.setTooltipKey ("preset.bar.tip");
        preset.onClick = [this] { if (presetBar != nullptr) presetBar->showMenu(); };
        output.onClick = [this] { chooseDevice (false); };
        input.onClick = [this] { chooseDevice (true); };
        rate.onClick = [this] { chooseRate(); };
        buffer.onClick = [this] { chooseBuffer(); };
        midi.onClick = [this] { chooseMidi(); };
        midi.setTooltipKey ("hb.midi.target.tip");
        const char* ids[3] = { "melodyChannel", "chordChannel", "drumChannel" };
        Field* fields[3] = { &chMelody, &chChords, &chDrums };
        for (int i = 0; i < 3; ++i)
        {
            fields[i]->setTooltipKey ("hb.channel.tip");
            fields[i]->onClick = [this, i, f = fields[i], id = ids[i]]
            {
                PopupMenu m;
                const int current = (int) std::lround (processor.params.getRawParameterValue (id)->load());
                for (int c = 1; c <= 16; ++c)
                    m.addItem (c, String (c), true, c == current);
                m.showMenuAsync (menuFor (*f), [this, id] (int r)
                {
                    if (r > 0)
                        if (auto* param = processor.params.getParameter (id))
                            param->setValueNotifyingHost (param->convertTo0to1 ((float) r));
                    refresh();
                });
                ignoreUnused (i);
            };
        }

        monitor.setAnimal (animal);
        monitor.attach (*processor.params.getParameter ("monitor"));
        monitor.setTooltipKey ("hb.monitor.tip");
        addAndMakeVisible (monitor);

        dry.setAnimal (animal);
        dryAttachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.params, "dry", dry);
        dry.setTooltip (pb::tr ("hb.knob.dry.tip"));
        dry.onValueChange = [this] { repaint(); };
        addAndMakeVisible (dry);

        about.setAnimal (animal);
        about.onClick = [] ()
        {
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, pb::tr ("cb.settings.about"),
                                              pb::tr ("cb.about.text", JucePlugin_VersionString));
        };
        addAndMakeVisible (about);

        // Darstellung: System | Hell | Dunkel (ds::Theme, gespeichert im Zustand "theme"; der Editor färbt um)
        appearance.setAnimal (animal);
        appearance.setStyle (8.0f, 3.0f, 12.0f);
        appearance.setSelected ((int) ds::Theme::get().getMode());
        appearance.onChange = [this] (int i)
        {
            const auto mode = (ds::ThemeMode) jlimit (0, 2, i);
            processor.uiState.setProperty ("theme", ds::Theme::modeToString (mode), nullptr);
            ds::Theme::get().setMode (mode);
        };
        addAndMakeVisible (appearance);

        const bool app = services != nullptr;
        for (auto* f : { &output, &input, &rate, &buffer, &midi })
            f->setEnabled (app);

        setSize (320 + 2 * shadowMargin, rowsHeight() + 2 * shadowMargin);
        refresh();
        startTimerHz (4);
    }

    static constexpr int rowH = 38;
    int rowsHeight() const { return 10 + 22 + 8 + rowH * 6 + 20 + 8 + 18 + 4 + 16 + 32 + 10 + 34 + 30 + 8 + 32 + 13 + 34 + 10; }

    void resized() override
    {
        auto c = contentArea();
        c.removeFromTop (22 + 8);
        for (auto* f : { &preset, &output, &input, &rate, &buffer, &midi })
        {
            auto row = c.removeFromTop (rowH);
            f->setBounds (row.withTrimmedLeft (106).withSizeKeepingCentre (row.getWidth() - 106, 32));
        }
        statusTop = c.getY();
        c.removeFromTop (20 + 8);
        channelLabelTop = c.getY();
        c.removeFromTop (18 + 4 + 16);
        auto ch = c.removeFromTop (32);
        const int w = (ch.getWidth() - 12) / 3;
        chMelody.setBounds (ch.removeFromLeft (w));
        ch.removeFromLeft (6);
        chChords.setBounds (ch.removeFromLeft (w));
        ch.removeFromLeft (6);
        chDrums.setBounds (ch);
        c.removeFromTop (10);
        monitor.setBounds (c.removeFromTop (34).withTrimmedLeft (4));
        auto dryRow = c.removeFromTop (30);
        dry.setBounds (dryRow.withTrimmedLeft (106).withTrimmedRight (48));
        dryTop = dryRow.getY();
        c.removeFromTop (8);
        auto themeRow = c.removeFromTop (32);
        appearance.setBounds (themeRow.withTrimmedLeft (106));
        themeTop = themeRow.getY();
        c.removeFromTop (13);
        about.setBounds (c.removeFromTop (34));
    }

    void paint (Graphics& g) override
    {
        PopoverPanel::paint (g);
        auto c = contentArea().toFloat();
        g.setColour (colour::muted);
        g.setFont (font (11.5f, Weight::bold));
        g.drawText (pb::tr ("cb.settings.title"), c.withHeight (22.0f).withTrimmedLeft (4.0f), Justification::centredLeft, false);

        const char* labels[6] = { "cb.settings.preset", "cb.settings.output", "cb.settings.input", "cb.settings.rate",
                                  "cb.settings.buffer", "hb.settings.midi" };
        Field* fields[6] = { &preset, &output, &input, &rate, &buffer, &midi };
        g.setFont (font (12.0f, Weight::semiBold));
        for (int i = 0; i < 6; ++i)
        {
            g.setColour (colour::muted);
            g.drawText (pb::tr (labels[i]), Rectangle<float> (c.getX() + 4.0f, (float) fields[i]->getY(), 96.0f, 32.0f), Justification::centredLeft, false);
        }

        const auto state = describeMidi (services);
        g.setColour (state.problem ? colour::record : colour::muted2);
        g.setFont (font (11.0f, Weight::semiBold));
        g.drawFittedText (services == nullptr ? pb::tr ("cb.settings.noApp") : state.problem ? state.text + " " + pb::tr ("hb.midi.help") : state.text,
                          Rectangle<int> ((int) c.getX() + 4, statusTop, (int) c.getWidth() - 8, 26), Justification::centredLeft, 2);

        g.setColour (colour::muted);
        g.setFont (font (12.0f, Weight::semiBold));
        g.drawText (pb::tr ("hb.settings.channels"), Rectangle<float> (c.getX() + 4.0f, (float) channelLabelTop, 200.0f, 18.0f), Justification::centredLeft, false);
        g.setFont (font (11.0f, Weight::semiBold));
        const char* captions[3] = { "hb.channel.melody", "hb.channel.chords", "hb.channel.drums" };
        Field* chFields[3] = { &chMelody, &chChords, &chDrums };
        for (int i = 0; i < 3; ++i)
            g.drawText (pb::tr (captions[i]), chFields[i]->getBounds().toFloat().translated (2.0f, -17.0f).withHeight (15.0f),
                        Justification::centredLeft, false);
        g.drawText (pb::tr ("hb.knob.dry"), Rectangle<float> (c.getX() + 4.0f, (float) dryTop, 96.0f, 30.0f), Justification::centredLeft, false);
        g.setFont (font (12.0f, Weight::semiBold));
        g.drawText (pb::tr ("cb.settings.theme"), Rectangle<float> (c.getX() + 4.0f, (float) themeTop, 96.0f, 32.0f), Justification::centredLeft, false);
        g.setFont (font (11.0f, Weight::semiBold));
        g.setColour (colour::text);
        g.setFont (numberFont (12.5f, Weight::bold));
        g.drawText (String (roundToInt (dry.getValue())) + " %", Rectangle<float> (c.getRight() - 46.0f, (float) dryTop, 46.0f, 30.0f), Justification::centredRight, false);

        g.setColour (colour::cardBorder);
        g.fillRect (c.getX(), (float) about.getY() - 7.0f, c.getWidth(), 1.0f);
    }

private:
    void timerCallback() override { refresh(); }

    void refresh()
    {
        if (presetBar != nullptr)
        {
            auto& m = processor.presets();
            auto name = m.getCurrentDisplayName();
            if (m.isModified()) name << " *";
            preset.setText (name);
        }
        const auto state = describeMidi (services);
        midi.setDot (state.colour);
        if (services != nullptr)
        {
            auto& dm = services->deviceManager;
            const auto setup = dm.getAudioDeviceSetup();
            output.setText (setup.outputDeviceName.isNotEmpty() ? setup.outputDeviceName : pb::tr ("hb.midi.offItem"));
            input.setText (setup.inputDeviceName.isNotEmpty() ? setup.inputDeviceName : pb::tr ("hb.midi.offItem"));
            if (auto* dev = dm.getCurrentAudioDevice())
            {
                rate.setText (String (roundToInt (dev->getCurrentSampleRate() / 100.0) / 10.0) + " kHz");
                const int size = dev->getCurrentBufferSizeSamples();
                buffer.setText (String (size) + String::fromUTF8 (" \xc2\xb7 ") + signedText (size * 1000.0 / dev->getCurrentSampleRate(), 1, false) + " ms");
            }
            const auto target = services->midiSender.getTarget();
            midi.setText (target == hb::MidiSender::virtualTarget ? String ("Critter Band")
                          : target == hb::MidiSender::noTarget ? pb::tr ("hb.midi.offItem")
                          : state.text.isNotEmpty() && services->midiSender.getStatus().name.isNotEmpty() ? services->midiSender.getStatus().name
                          : target.fromFirstOccurrenceOf (":", false, false));
        }
        else
            for (auto* f : { &output, &input, &rate, &buffer, &midi })
                f->setText (String::fromUTF8 ("\xe2\x80\x93"));

        const char* ids[3] = { "melodyChannel", "chordChannel", "drumChannel" };
        Field* fields[3] = { &chMelody, &chChords, &chDrums };
        for (int i = 0; i < 3; ++i)
            fields[i]->setText (String ((int) std::lround (processor.params.getRawParameterValue (ids[i])->load())));
        repaint();
    }

    void chooseDevice (bool isInput)
    {
        auto& dm = services->deviceManager;
        auto* type = dm.getCurrentDeviceTypeObject();
        if (type == nullptr)
            return;
        const auto names = type->getDeviceNames (isInput);
        const auto setup = dm.getAudioDeviceSetup();
        PopupMenu m;
        const auto current = isInput ? setup.inputDeviceName : setup.outputDeviceName;
        for (int i = 0; i < names.size(); ++i)
            m.addItem (i + 1, names[i], true, names[i] == current);
        m.showMenuAsync (menuFor (isInput ? input : output), [this, names, isInput] (int r)
        {
            if (r <= 0) return;
            auto s = services->deviceManager.getAudioDeviceSetup();
            (isInput ? s.inputDeviceName : s.outputDeviceName) = names[r - 1];
            services->deviceManager.setAudioDeviceSetup (s, true);
            refresh();
        });
    }

    void chooseRate()
    {
        auto* dev = services->deviceManager.getCurrentAudioDevice();
        if (dev == nullptr) return;
        const auto rates = dev->getAvailableSampleRates();
        PopupMenu m;
        for (int i = 0; i < rates.size(); ++i)
            m.addItem (i + 1, String (rates[i] / 1000.0, 1) + " kHz", true, std::abs (rates[i] - dev->getCurrentSampleRate()) < 1.0);
        m.showMenuAsync (menuFor (rate), [this, rates] (int r)
        {
            if (r <= 0) return;
            auto s = services->deviceManager.getAudioDeviceSetup();
            s.sampleRate = rates[r - 1];
            services->deviceManager.setAudioDeviceSetup (s, true);
            refresh();
        });
    }

    void chooseBuffer()
    {
        auto* dev = services->deviceManager.getCurrentAudioDevice();
        if (dev == nullptr) return;
        const auto sizes = dev->getAvailableBufferSizes();
        PopupMenu m;
        for (int i = 0; i < sizes.size(); ++i)
            m.addItem (i + 1, String (sizes[i]) + String::fromUTF8 (" \xc2\xb7 ") + signedText (sizes[i] * 1000.0 / dev->getCurrentSampleRate(), 1, false) + " ms",
                       true, sizes[i] == dev->getCurrentBufferSizeSamples());
        m.showMenuAsync (menuFor (buffer), [this, sizes] (int r)
        {
            if (r <= 0) return;
            auto s = services->deviceManager.getAudioDeviceSetup();
            s.bufferSize = sizes[r - 1];
            services->deviceManager.setAudioDeviceSetup (s, true);
            refresh();
        });
    }

    void chooseMidi()
    {
        StringArray ids { hb::MidiSender::virtualTarget };
        PopupMenu m;
        const auto current = services->midiSender.getTarget();
        m.addItem (1, pb::tr ("hb.midi.virtual"), true, current == hb::MidiSender::virtualTarget);
        for (const auto& d : MidiOutput::getAvailableDevices())
        {
            if (d.name.containsIgnoreCase ("Critter Band") || d.name.containsIgnoreCase ("Hummingbird"))
                continue;   // nie an sich selbst
            ids.add ("device:" + d.identifier);
            m.addItem (ids.size(), d.name, true, current == ids[ids.size() - 1]);
        }
        ids.add (hb::MidiSender::noTarget);
        m.addItem (ids.size(), pb::tr ("hb.midi.offItem"), true, current == hb::MidiSender::noTarget);
        m.showMenuAsync (menuFor (midi), [this, ids] (int r)
        {
            if (r > 0 && services->setMidiTarget)
                services->setMidiTarget (ids[r - 1]);
            refresh();
        });
    }

    HummingbirdProcessor& processor;
    hb::AppServices* services;
    pb::PresetBar* presetBar;
    Animal animal;
    Field preset, output, input, rate, buffer, midi;
    Field chMelody { Field::Style::filled }, chChords { Field::Style::filled }, chDrums { Field::Style::filled };
    Toggle monitor { "hb.monitor", true };
    FlatSlider dry;
    std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> dryAttachment;
    Button about { "cb.settings.about" };
    Segmented appearance { { "cb.theme.system", "cb.theme.light", "cb.theme.dark" } };
    int statusTop = 0, channelLabelTop = 0, dryTop = 0, themeTop = 0;
};
}

//==============================================================================
HummingbirdEditor::HummingbirdEditor (HummingbirdProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&lookAndFeel);
    startTime = Time::getMillisecondCounterHiRes() / 1000.0;

    content.painter = [this] (Graphics& g)
    {
        g.fillAll (style (animal).pageBg);
        paintHeader (g);
    };
    addAndMakeVisible (content);

    tabs.onChange = [this] (int a) { show (a, recordMode); };
    content.addAndMakeVisible (tabs);

    modeSwitch.setDots ({ colour::live, colour::record });
    modeSwitch.setStyle (9.0f, 4.0f, 13.0f);
    modeSwitch.setTooltipKey ("cb.mode.tip");
    modeSwitch.onChange = [this] (int i) { show (animal, i == 1); };
    content.addAndMakeVisible (modeSwitch);

    instrumentButton.setTooltipKey ("hb.instrument.tip");
    instrumentButton.onClick = [this] { showInstrumentPopover(); };
    content.addAndMakeVisible (instrumentButton);

    micButton.setTooltipKey ("cb.mic.tip");
    micButton.onClick = [this] { showMicPopover(); };
    content.addAndMakeVisible (micButton);

    settingsButton.setIcon (Icon::gear, colour::keyText, 18.0f);
    settingsButton.setTooltipKey ("hb.settings.tip");
    settingsButton.onClick = [this] { showSettingsPopover(); };
    content.addAndMakeVisible (settingsButton);

    livePages[0] = std::make_unique<HummingbirdLive> (processor);
    livePages[1] = std::make_unique<BeeLive> (processor);
    livePages[2] = std::make_unique<FrogLive> (processor);
    for (int a = 0; a < numAnimals; ++a)
    {
        content.addChildComponent (*livePages[a]);
        recordViews[a] = std::make_unique<RecordView> (processor, (Animal) a);
        content.addChildComponent (*recordViews[a]);
    }

    presetBar = std::make_unique<pb::PresetBar> (processor.presets());
    presetBar->setAlpha (0.0f);
    presetBar->setInterceptsMouseClicks (false, false);
    content.addAndMakeVisible (*presetBar);

    content.addAndMakeVisible (content.layer);

    if (auto* services = hb::AppServices::get())
        services->midiSender.onStatusChanged = [safe = SafePointer<HummingbirdEditor> (this)]
        {
            if (safe != nullptr)
                safe->checkMidiService();
        };

    processor.getInstrumentHost().onScanFinished = [safe = SafePointer<HummingbirdEditor> (this)]
    {
        if (safe == nullptr)
            return;
        // neu gefundene Plug-ins bekommen im Popover das Badge "neu"
        safe->newlyFound.clear();
        for (const auto& d : safe->processor.getInstrumentHost().getInstruments())
        {
            bool known = false;
            for (const auto& k : safe->knownBeforeScan)
                known = known || k.fileOrIdentifier == d.fileOrIdentifier;
            if (! known)
                safe->newlyFound.add (d.fileOrIdentifier);
        }
        safe->updateInstrumentButton();
        if (safe->processor.getInstrumentHost().getInstruments().isEmpty())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, pb::tr ("hb.instruments"), pb::tr ("hb.instruments.none"));
    };

    processor.addChangeListener (this);

    // Hell / Dunkel: gespeicherte Wahl (sonst bleibt, was ds::Theme hat: System bzw. für Bilder erzwungen)
    if (processor.uiState.hasProperty ("theme"))
        ds::Theme::get().setMode (ds::Theme::modeFromString (processor.uiState.getProperty ("theme").toString()));
    ds::Theme::get().addChangeListener (this);
    applyTheme();

    int startAnimal = (int) processor.uiState.getProperty ("animal", 0);
    bool startRecord = (bool) processor.uiState.getProperty ("recordMode", false);

    // nur für Bildschirmfotos (EditorSnapshot): HB_ANIMAL = hummingbird|bee|frog, HB_MODE = live|rec, HB_DEMO = 1 (Beispielspur)
    const auto envAnimal = SystemStats::getEnvironmentVariable ("HB_ANIMAL", {});
    const auto envMode = SystemStats::getEnvironmentVariable ("HB_MODE", {});
    if (envAnimal.isNotEmpty())
        startAnimal = envAnimal == "bee" ? 1 : envAnimal == "frog" ? 2 : 0;
    if (envMode.isNotEmpty())
        startRecord = envMode == "rec";
    if (SystemStats::getEnvironmentVariable ("HB_DEMO", {}).isNotEmpty())
    {
        const auto key = SystemStats::getEnvironmentVariable ("HB_DEMO_KEY", {});   // <Grundton>:<Tonleiter>
        if (key.containsChar (':'))
        {
            auto* root = processor.params.getParameter ("root");
            auto* scale = processor.params.getParameter ("scale");
            root->setValueNotifyingHost (root->convertTo0to1 ((float) key.upToFirstOccurrenceOf (":", false, false).getIntValue()));
            scale->setValueNotifyingHost (scale->convertTo0to1 ((float) key.fromFirstOccurrenceOf (":", false, false).getIntValue()));
        }
        processor.loadDemo (startAnimal);
        processor.sendSynchronousChangeMessage();
        for (auto& page : livePages)
            page->demo = true;
    }

    show (startAnimal, startRecord);

    // Größe: frei größer ziehbar (Fensterrahmen von Windows), nie kleiner als heute; das Fenster merkt sich Größe und Lage
    setResizable (false, false);
    int startW = minWidth, startH = minHeight;
    if (const auto size = SystemStats::getEnvironmentVariable ("HB_SIZE", {}); size.containsChar ('x'))   // nur Bilder/Tests
    {
        startW = jmax (minWidth, size.upToFirstOccurrenceOf ("x", false, false).getIntValue());
        startH = jmax (minHeight, size.fromFirstOccurrenceOf ("x", false, false).getIntValue());
    }
    setSize (startW, startH);
    sizeRestored = true;
    timerCallback();   // Szenen gleich einmal stellen (auch für Bilder ohne laufenden Timer)
    if (const auto pop = SystemStats::getEnvironmentVariable ("HB_POPOVER", {}); pop == "instrument")
        showInstrumentPopover();   // nur für Bildschirmfotos
    else if (pop == "settings")
        showSettingsPopover();
    else if (pop == "mic")
        showMicPopover();
    else if (pop == "findkey" && recordMode)
        recordViews[animal]->showKeyFinder();
    else if (pop == "tempo" && recordMode)
        recordViews[animal]->showTempoPopover();
    if (SystemStats::getEnvironmentVariable ("HB_RECORDING", {}).isNotEmpty() && recordMode)
    {
        processor.setCountIn (false);   // nur für Bildschirmfotos: Aufnahme läuft
        processor.startRecording (animal == 2 ? HummingbirdProcessor::recordDrums : HummingbirdProcessor::recordMelody);
        processor.sendSynchronousChangeMessage();
        recordViews[animal]->tick (0.0);
    }
    if (const auto drop = SystemStats::getEnvironmentVariable ("HB_DROP", {}); drop.isNotEmpty())
    {
        // nur für Bildschirmfotos: MIDI wird gerade hereingezogen (Reiter drop = 0..2 markiert, Marke bei Schlag 4)
        fileDragActive = true;
        tabs.setDropHover (drop.getIntValue() != animal ? drop.getIntValue() : -1);
        if (recordMode)
            recordViews[animal]->setDropMarker (4.0);
    }
    startTimerHz (60);
}

HummingbirdEditor::~HummingbirdEditor()
{
    stopTimer();
    content.layer.close();
    processor.setEditMode (false);   // ohne Fenster (Plugin im Host) spielt Live wieder
    processor.getInstrumentHost().onScanFinished = nullptr;
    if (auto* services = hb::AppServices::get())
        services->midiSender.onStatusChanged = nullptr;
    processor.removeChangeListener (this);
    if (auto* t = ds::Theme::getIfExists())
        t->removeChangeListener (this);
    setLookAndFeel (nullptr);
}

void HummingbirdEditor::show (int a, bool record)
{
    // Wechsel von Tier oder Modus stoppt die Wiedergabe (Play spielt immer nur die Spur des gezeigten Tiers)
    if (processor.isPreviewing() && (jlimit (0, numAnimals - 1, a) != animal || record != recordMode))
        processor.stopPreview();
    animal = jlimit (0, numAnimals - 1, a);
    recordMode = record;
    processor.setEditMode (recordMode);
    processor.setLiveAnimal (animal);     // Live-Schalter und Ausgabe des gezeigten Tiers   // Live und Edit getrennt: im Edit Mode spielt Live nicht mit
    content.layer.close();
    for (int i = 0; i < numAnimals; ++i)
    {
        livePages[i]->setVisible (i == animal && ! recordMode);
        recordViews[i]->setVisible (i == animal && recordMode);
    }
    tabs.setSelected (animal);
    for (auto* c : std::initializer_list<Clickable*> { &tabs, &modeSwitch, &instrumentButton, &settingsButton, &micButton })
        c->setAnimal ((Animal) animal);
    modeSwitch.setSelected (recordMode ? 1 : 0);
    processor.uiState.setProperty ("animal", animal, nullptr);
    processor.uiState.setProperty ("recordMode", recordMode, nullptr);
    // alter Seiten-Schlüssel für ältere Versionen: 0 Singen, 1 Beatbox, 2 Aufnehmen
    processor.uiState.setProperty ("page", recordMode ? 2 : (animal == 2 ? 1 : 0), nullptr);

    // Frog erkennt Beatbox, Hummingbird und Bee singen (Melodie und Akkorde)
    if (auto* mode = processor.params.getParameter ("mode"))
        mode->setValueNotifyingHost (mode->convertTo0to1 ((float) (animal == 2 ? HummingbirdProcessor::modeBeatbox : HummingbirdProcessor::modeSing)));

    updateInstrumentButton();
    repaint();
}

void HummingbirdEditor::languageChanged()
{
    for (auto& v : recordViews)
        v->languageChanged();
    content.layer.close();
    updateInstrumentButton();
    resized();
    repaint();
}

void HummingbirdEditor::changeListenerCallback (ChangeBroadcaster* source)
{
    if (source == ds::Theme::getIfExists())
    {
        applyTheme();
        return;
    }
    updateInstrumentButton();
}

void HummingbirdEditor::applyTheme()
{
    const bool dark = ds::isDark();
    cb::theme::apply (dark);
    lookAndFeel.refreshColours();
    sendLookAndFeelChange();
    if (auto* top = getTopLevelComponent())
        top->repaint();
    repaint();
}

void HummingbirdEditor::updateInstrumentButton()
{
    auto& host = processor.getInstrumentHost();
    const float vol = processor.params.getRawParameterValue (HummingbirdProcessor::volumeParamId (animal))->load();
    const auto name = host.isScanning() ? pb::tr ("hb.instruments.scanning", roundToInt (host.getScanProgress() * 100.0f))
                                        : processor.getInstrumentName (animal);
    instrumentButton.set (name, dbText (vol));
    const auto error = processor.getInstrumentError (animal);
    instrumentButton.setTooltip (error);
    if (error.isEmpty())
        instrumentButton.setTooltipKey ("hb.instrument.tip");
}

void HummingbirdEditor::showInstrumentPopover()
{
    auto& layer = content.layer;
    if (layer.getContent() != nullptr && instrumentButton.isEnabled() && dynamic_cast<InstrumentPopover*> (layer.getContent()) != nullptr)
    {
        layer.close();
        return;
    }
    auto pop = std::make_unique<InstrumentPopover> (processor, animal, newlyFound);
    const int slot = animal;
    pop->onChoose = [this, slot] (const PluginDescription* d)
    {
        content.layer.close();
        if (d == nullptr)
        {
            processor.unloadInstrument (slot);
            updateInstrumentButton();
        }
        else
            loadInstrument (*d, slot);
    };
    pop->onScan = [this]
    {
        knownBeforeScan = processor.getInstrumentHost().getInstruments();
        processor.getInstrumentHost().startScan();
        updateInstrumentButton();
    };
    pop->onFile = [this]
    {
        content.layer.close();
        chooseInstrumentFile();
    };
    instrumentButton.setOpen (true);
    layer.show (std::move (pop), layer.getLocalArea (&instrumentButton, instrumentButton.getLocalBounds()),
                true, true, 6, [safe = SafePointer<HummingbirdEditor> (this)] { if (safe != nullptr) safe->instrumentButton.setOpen (false); });
}

void HummingbirdEditor::showSettingsPopover()
{
    auto& layer = content.layer;
    if (dynamic_cast<SettingsPopover*> (layer.getContent()) != nullptr)
    {
        layer.close();
        return;
    }
    settingsButton.setLatched (true);
    layer.show (std::make_unique<SettingsPopover> (processor, presetBar.get(), animal),
                layer.getLocalArea (&settingsButton, settingsButton.getLocalBounds()), true, true, 6,
                [safe = SafePointer<HummingbirdEditor> (this)] { if (safe != nullptr) safe->settingsButton.setLatched (false); });
}

void HummingbirdEditor::showMicPopover()
{
    auto& layer = content.layer;
    if (dynamic_cast<MicPopover*> (layer.getContent()) != nullptr)
    {
        layer.close();
        return;
    }
    micButton.setOpen (true);
    layer.show (std::make_unique<MicPopover> (processor, (Animal) animal), layer.getLocalArea (&micButton, micButton.getLocalBounds()),
                true, true, 6, [safe = SafePointer<HummingbirdEditor> (this)] { if (safe != nullptr) safe->micButton.setOpen (false); });
}

void HummingbirdEditor::chooseInstrumentFile()
{
    const int slot = animal;
    chooser = std::make_unique<FileChooser> (pb::tr ("hb.instruments.load"), File ("C:\\Program Files\\Common Files\\VST3"), "*.vst3");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectDirectories,
                          [safe = SafePointer<HummingbirdEditor> (this), slot] (const FileChooser& fc)
                          {
                              if (safe == nullptr || fc.getResult() == File())
                                  return;
                              PluginDescription desc;
                              String error;
                              if (safe->processor.getInstrumentHost().describeFile (fc.getResult(), desc, error))
                                  safe->loadInstrument (desc, slot);
                              else
                                  AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, pb::tr ("cb.inst.title"), error);
                          });
}

void HummingbirdEditor::loadInstrument (const PluginDescription& desc, int slot)
{
    instrumentButton.set (pb::tr ("hb.instruments.loading", desc.name), {});
    Timer::callAfterDelay (30, [safe = SafePointer<HummingbirdEditor> (this), desc, slot]
    {
        if (safe == nullptr)
            return;
        String error;
        if (! safe->processor.loadInstrument (desc, error, slot))
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, pb::tr ("cb.inst.title"), error);
        safe->updateInstrumentButton();
    });
}

void HummingbirdEditor::checkMidiService()
{
    // Windows-MIDI-Dienst hängt: einmal deutlich sagen, was los ist und was hilft
    if (auto* services = hb::AppServices::get())
        if (services->midiSender.getStatus().state == hb::MidiSender::State::serviceHung && ! midiHungShown)
        {
            midiHungShown = true;
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, pb::tr ("hb.midi.hung.title"), pb::tr ("hb.midi.hung.message"));
        }
}

void HummingbirdEditor::timerCallback()
{
    // MIDI-Ziehen: über einem anderen Reiter verweilt -> Tier wechseln, das Ziehen läuft weiter
    if (fileDragActive && dragTab >= 0 && Time::getMillisecondCounterHiRes() * 0.001 - dragTabSince >= dragSwitchSeconds)
    {
        const int target = dragTab;
        dragTab = -1;
        show (target, recordMode);
        tabs.setDropHover (target);
        repaint();
    }

    // nicht animieren, wenn das Fenster minimiert ist (Erkennung läuft unabhängig im Audio-Thread)
    if (auto* peer = getPeer())
        if (peer->isMinimised())
            return;

    const double t = Time::getMillisecondCounterHiRes() / 1000.0 - startTime;
    ++frame;
    if (! recordMode)
        livePages[animal]->tick (t);
    else if (frame % 2 == 0)
        recordViews[animal]->tick (t);

    // Mikro-LED: Pegel gegen die Schwelle des aktuellen Tiers (Frog: Beatbox)
    micButton.setLevel (processor.getInputLevelDb(), processor.params.getRawParameterValue (animal == 2 ? "beatGate" : "gate")->load());

    const bool scanning = processor.getInstrumentHost().isScanning();
    if ((scanning || wasScanning) && frame % 10 == 0)
        updateInstrumentButton();
    wasScanning = scanning;

    pollWindowButtons();

    if (frame % 30 == 0)
    {
        updateInstrumentButton();   // Lautstärke kann sich im Popover ändern
        checkMidiService();
    }
}

void HummingbirdEditor::paintHeader (Graphics& g)
{
    const auto header = Rectangle<float> (0.0f, 0.0f, (float) designWidth, (float) headerHeight);
    g.setColour (colour::card);
    g.fillRect (header);
    g.setColour (colour::cardBorder);
    g.fillRect (header.getX(), header.getBottom() - 1.0f, header.getWidth(), 1.0f);

    drawAnimalLogo (g, Rectangle<float> (16.0f, 10.0f, 44.0f, 44.0f), (Animal) animal);

    g.setColour (colour::text);
    g.setFont (font (16.0f, Weight::extraBold).withExtraKerningFactor (-0.01f));
    g.drawText ("Critter Band", Rectangle<float> (72.0f, 14.0f, 124.0f, 20.0f), Justification::centredLeft, false);
    g.setColour (colour::muted2);
    g.setFont (font (11.5f, Weight::semiBold));
    static const char* roles[3] = { "cb.role.lead", "cb.role.chords", "cb.role.drums" };
    g.drawText (pb::tr (roles[animal]), Rectangle<float> (72.0f, 35.0f, 124.0f, 15.0f), Justification::centredLeft, false);
}

void HummingbirdEditor::paint (Graphics& g)
{
    g.fillAll (style (animal).pageBg);
    // Kopfzeile über die ganze Breite (der Inhalt ist beim Vergrößern mittig skaliert)
    const float headerBottom = (float) titleHeight + (float) headerHeight * contentScale;
    g.setColour (colour::card);
    g.fillRect (0.0f, 0.0f, (float) getWidth(), headerBottom);
    g.setColour (colour::cardBorder);
    g.fillRect (0.0f, headerBottom - contentScale, (float) getWidth(), contentScale);
    paintTitleBar (g);
}

//==============================================================================
// MIDI hereinziehen
namespace
{
    String firstMidiFile (const StringArray& files)
    {
        for (const auto& f : files)
            if (f.endsWithIgnoreCase (".mid") || f.endsWithIgnoreCase (".midi"))
                return f;
        return {};
    }
}

bool HummingbirdEditor::isInterestedInFileDrag (const StringArray& files)
{
    return firstMidiFile (files).isNotEmpty();
}

void HummingbirdEditor::fileDragEnter (const StringArray&, int x, int y)  { updateFileDrag ({ x, y }); }
void HummingbirdEditor::fileDragMove (const StringArray&, int x, int y)   { updateFileDrag ({ x, y }); }
void HummingbirdEditor::fileDragExit (const StringArray&)                 { endFileDrag(); }

void HummingbirdEditor::updateFileDrag (Point<int> pos)
{
    if (! fileDragActive)
    {
        fileDragActive = true;
        repaint();
    }
    const int t = tabs.tabAt (tabs.getLocalPoint (this, pos).toFloat());
    if (t >= 0 && t != animal)
    {
        if (t != dragTab)
        {
            dragTab = t;
            dragTabSince = Time::getMillisecondCounterHiRes() * 0.001;
        }
    }
    else
        dragTab = -1;
    tabs.setDropHover (t >= 0 && t != animal ? t : -1);

    // Ablage-Marke im Edit Mode
    for (int i = 0; i < numAnimals; ++i)
        recordViews[i]->setDropMarker (-1.0);
    if (recordMode)
    {
        auto& rv = *recordViews[animal];
        rv.setDropMarker (rv.dropBeatAt (rv.getLocalPoint (this, pos)));
    }
}

void HummingbirdEditor::endFileDrag()
{
    fileDragActive = false;
    dragTab = -1;
    tabs.setDropHover (-1);
    for (int i = 0; i < numAnimals; ++i)
        recordViews[i]->setDropMarker (-1.0);
    repaint();
}

void HummingbirdEditor::filesDropped (const StringArray& files, int x, int y)
{
    const auto path = firstMidiFile (files);
    auto& rv = *recordViews[animal];
    double beat = recordMode ? rv.dropBeatAt (rv.getLocalPoint (this, Point<int> (x, y))) : -1.0;
    endFileDrag();
    if (path.isEmpty())
        return;
    if (beat < 0.0)
        beat = 0.0;   // nicht über der Spur (oder Live): am Anfang

    // die eigene Spur auf sich selbst fallen lassen ("In die DAW" ins selbe Tier) ändert nichts
    const File file (path);
    if (file == DawButton::lastDragFile && animal == DawButton::lastDragAnimal)
        return;

    if (processor.importMidi (file, animal, beat, rv.getGridBeats()))
        show (animal, true);   // Ergebnis zeigen: Edit Mode des Tiers
}

void HummingbirdEditor::paintOverChildren (Graphics& g)
{
    if (! fileDragActive)
        return;
    // Hinweis unten mittig: wohin der Import geht und dass ein Reiter umschaltet
    const auto text = pb::tr ("cb.drop.hint", String (style (animal).nameKey)) + String::fromUTF8 ("  \xc2\xb7  ") + pb::tr ("cb.drop.tabs");
    const auto f = font (13.0f * contentScale, Weight::semiBold);
    const float w = GlyphArrangement::getStringWidth (f, text) + 32.0f * contentScale;
    const auto pill = Rectangle<float> (w, 34.0f * contentScale).withCentre ({ getWidth() * 0.5f, getHeight() - 34.0f * contentScale });
    g.setColour (colour::shadow.withAlpha (0.25f));
    g.fillRoundedRectangle (pill.translated (0.0f, 2.0f), pill.getHeight() * 0.5f);
    g.setColour (style (animal).ink);
    g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
    g.setColour (Colours::white);
    g.setFont (f);
    g.drawText (text, pill, Justification::centred, false);
}

Rectangle<int> HummingbirdEditor::windowButtonArea() const
{
    return getLocalBounds().removeFromTop (titleHeight).removeFromRight (3 * windowButtonWidth);
}

bool HummingbirdEditor::isMaximised() const
{
    if (auto* w = findParentComponentOfClass<ResizableWindow>())
        return w->isFullScreen();
    return false;
}

HummingbirdEditor::WindowPart HummingbirdEditor::windowPartAt (Point<int> p) const
{
    // nur Rechtecke vergleichen (kein hitTest: das fragt Windows und käme hierher zurück)
    const auto buttons = windowButtonArea();
    if (buttons.contains (p))
    {
        const int i = jlimit (0, 2, (p.x - buttons.getX()) / jmax (1, windowButtonWidth));
        return i == 0 ? WindowPart::minimise : i == 1 ? WindowPart::maximise : WindowPart::close;
    }
    return p.y >= 0 && p.y < titleHeight ? WindowPart::caption : WindowPart::none;
}

void HummingbirdEditor::pollWindowButtons()
{
    int hover = -1;
    bool isDown = false;
    if (isShowing())
    {
        const auto part = windowPartAt (getMouseXYRelative());
        hover = part == WindowPart::minimise ? 0 : part == WindowPart::maximise ? 1 : part == WindowPart::close ? 2 : -1;
        isDown = hover >= 0 && ModifierKeys::getCurrentModifiersRealtime().isLeftButtonDown();
    }
    if (hover != hoveredWindowButton || isDown != windowButtonDown)
    {
        hoveredWindowButton = hover;
        windowButtonDown = isDown;
        repaint (windowButtonArea());
    }
}

void HummingbirdEditor::paintTitleBar (Graphics& g)
{
    if (titleHeight == 0)
        return;

    // App-Icon und Name links, Fensterknöpfe rechts (46 x 32 wie Windows 11), alles in der App-Farbe
    const auto icon = ImageCache::getFromMemory (HbFonts::critterbandicon256_png, HbFonts::critterbandicon256_pngSize);
    g.drawImage (icon, Rectangle<float> (12.0f, 8.0f, 16.0f, 16.0f), RectanglePlacement::centred);
    g.setColour (colour::muted);
    g.setFont (font (12.0f, Weight::semiBold));
    g.drawText ("Critter Band", Rectangle<float> (36.0f, 0.0f, 200.0f, (float) titleHeight), Justification::centredLeft, false);

    auto r = windowButtonArea().toFloat();
    const char* icons[] = { "M4 10h12",
                            isMaximised() ? "M7 4.5h8.5v8.5 M4.5 7h8.5v8.5h-8.5z" : "M4.5 4.5h11v11h-11z",
                            "M5.5 5.5l9 9 M14.5 5.5l-9 9" };
    for (int i = 0; i < 3; ++i)
    {
        auto cell = r.removeFromLeft ((float) windowButtonWidth);
        auto glyph = colour::keyText;
        if (i == hoveredWindowButton)
        {
            if (i == 2)   // Schließen: Windows-Rot, Zeichen weiß
            {
                g.setColour (Colour (0xffc42b1c).withAlpha (windowButtonDown ? 0.85f : 1.0f));
                glyph = Colours::white;
            }
            else
                g.setColour (theme::pick (Colours::black, Colours::white).withAlpha (windowButtonDown ? 0.10f : 0.06f));
            g.fillRect (cell);
        }
        Path p = Drawable::parseSVGPath (icons[i]);
        const auto box = Rectangle<float> (10.0f, 10.0f).withCentre (cell.getCentre());
        p.applyTransform (AffineTransform::scale (10.0f / 12.0f).translated (box.getX() - 3.3f, box.getY() - 3.3f));
        g.setColour (glyph);
        g.strokePath (p, PathStrokeType (1.0f));
    }
}

void HummingbirdEditor::resized()
{
    // Inhalt unter der Titelleiste: gleichmäßig skaliert (Seitenverhältnis bleibt), waagrecht mittig, oben bündig
    const float avail = (float) jmax (1, getHeight() - titleHeight);
    const float scale = jmax (0.1f, jmin ((float) getWidth() / (float) designWidth, avail / (float) designHeight));
    contentScale = scale;
    const float offsetX = ((float) getWidth() - (float) designWidth * scale) * 0.5f;
    content.setBounds (0, 0, designWidth, designHeight);
    content.setTransform (AffineTransform::scale (scale).translated (offsetX, (float) titleHeight));
    content.layer.setBounds (0, 0, designWidth, designHeight);

    // Kopfzeile: Logo 44 | Name 124 | Reiter | flex | Modus | Instrument 206 | Zahnrad 38 (gap 12, padding 16)
    tabs.setBounds (72 + 124 + 12, 10, AnimalTabs::preferredWidth(), 44);
    settingsButton.setBounds (designWidth - 16 - 38, 13, 38, 38);
    micButton.setBounds (settingsButton.getX() - 8 - 38, 13, 38, 38);
    instrumentButton.setBounds (micButton.getX() - 12 - 206, 13, 206, 38);
    const auto modeFont = font (13.0f, Weight::bold);
    const float liveW = 28.0f + 13.0f + GlyphArrangement::getStringWidth (modeFont, "Live");
    const float recW = 28.0f + 13.0f + GlyphArrangement::getStringWidth (modeFont, pb::tr ("cb.mode.record"));
    const int modeW = (int) std::ceil (liveW + recW + 4.0f + 8.0f);
    modeSwitch.setWidths ({ liveW, recW });
    modeSwitch.setBounds (instrumentButton.getX() - 12 - modeW, 12, modeW, 40);
    presetBar->setBounds (settingsButton.getBounds());

    for (int a = 0; a < numAnimals; ++a)
    {
        livePages[a]->setBounds (0, headerHeight, designWidth, designHeight - headerHeight);
        recordViews[a]->setBounds (0, headerHeight, designWidth, designHeight - headerHeight);
    }
}
