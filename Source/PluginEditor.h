#pragma once

/*
    Critter Band (früher Hummingbird): Fenster in Designgröße 1060 x 720, proportional skaliert, flach und hell.
    Kopfzeile: Logo-Tier, Name + Rolle, Tier-Reiter (Hummingbird · Bee · Frog), Modus (Live | Aufnehmen, gilt für alle
    Tiere), Instrument des Tiers (Popover mit Liste, Suche, Lautstärke) und Einstellungen (Popover).
*/

#include "PluginProcessor.h"
#include "Ui/Controls.h"
#include "Ui/LivePages.h"
#include "Ui/RecordView.h"
#include "Ui/MicPopover.h"

namespace cb
{
/** Tier-Reiter: Segmentleiste #F1F2F4, aktiver Reiter in der Tinte des Tiers mit weißem Text. */
class AnimalTabs : public Clickable
{
public:
    void setSelected (int a)                     { selected = a; repaint(); }
    std::function<void (int)> onChange;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    juce::String getTooltip() override;
    static int preferredWidth();
    /** Reiter unter dem Punkt (eigene Koordinaten), -1 = keiner. */
    int tabAt (juce::Point<float>) const;
    /** MIDI wird über einen Reiter gezogen: dezente Markierung (gestrichelter Rahmen in der Tierfarbe), -1 = aus. */
    void setDropHover (int t)                    { if (t != dropHover) { dropHover = t; repaint(); } }

private:
    juce::Rectangle<float> tab (int i) const;
    int selected = 0, hoverTab = -1, dropHover = -1;
};

/** Instrument-Knopf (206 x 38): Stecker-Kachel, Name + Lautstärke, Chevron. */
class InstrumentButton : public Clickable
{
public:
    void set (const juce::String& name, const juce::String& volume) { title = name; sub = volume; repaint(); }
    void setOpen (bool o)                        { open = o; repaint(); }
    void paint (juce::Graphics&) override;

private:
    juce::String title, sub;
    bool open = false;
};

/** Wurzel des Inhalts: Kopfzeile, Seiten, Popover-Ebene. */
class Root : public juce::Component, public PopoverRoot
{
public:
    PopoverLayer& popoverLayer() override        { return layer; }
    PopoverLayer layer;
    std::function<void (juce::Graphics&)> painter;
    void paint (juce::Graphics& g) override      { if (painter) painter (g); }
};
}

//==============================================================================
class HummingbirdEditor : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          private juce::ChangeListener,
                          private juce::Timer,
                          private pb::i18n::Listener
{
public:
    explicit HummingbirdEditor (HummingbirdProcessor&);
    ~HummingbirdEditor() override;

    static constexpr int designWidth = 1060, designHeight = 720, headerHeight = 64;
    /** Eigene Titelleiste (wie der Faderhaus-Launcher): App-Icon, Name, Fensterknöpfe; nahtlos in der App-Farbe. */
   #if JUCE_LINUX
    static constexpr int titleHeight = 0, windowButtonWidth = 0;   // Titelleiste kommt von der Desktop-Umgebung
   #else
    static constexpr int titleHeight = 32, windowButtonWidth = 46;
   #endif
    static constexpr int minWidth = designWidth, minHeight = designHeight + titleHeight;   // heutige Größe = Minimum

    /** Für das Fenster (Windows): Ziehfläche und Fensterknöpfe (Andocken, Snap-Layouts am Maximieren). */
    enum class WindowPart { none, caption, minimise, maximise, close };
    WindowPart windowPartAt (juce::Point<int>) const;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    /** MIDI hereinziehen (Explorer, FL, "In die DAW" aus Critter Band): über einem Tier-Reiter kurz verweilen
        (dragSwitchSeconds) schaltet das Tier um, Loslassen importiert in das gezeigte Tier (im Edit Mode an der
        Ablagestelle, sonst am Anfang) und zeigt den Edit Mode. Undo nimmt den Import zurück. */
    static constexpr double dragSwitchSeconds = 0.4;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int x, int y) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    /** Tier (0 Hummingbird, 1 Bee, 2 Frog) und Modus (false = Live, true = Aufnehmen); beides gespeichert. */
    void show (int animal, bool record);
    int getAnimal() const noexcept               { return animal; }
    bool isRecordMode() const noexcept           { return recordMode; }

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void languageChanged() override;
    void paintHeader (juce::Graphics&);
    void paintTitleBar (juce::Graphics&);
    juce::Rectangle<int> windowButtonArea() const;
    bool isMaximised() const;
    void pollWindowButtons();
    float contentScale = 1.0f;
    int hoveredWindowButton = -1;
    bool windowButtonDown = false;
    void updateInstrumentButton();
    /** Hell/Dunkel übernehmen (ds::Theme): Farben setzen, alles neu zeichnen. */
    void applyTheme();
    void updateFileDrag (juce::Point<int>);
    void endFileDrag();
    bool fileDragActive = false;
    int dragTab = -1;
    double dragTabSince = 0.0;
    void showInstrumentPopover();
    void showSettingsPopover();
    void showMicPopover();
    void chooseInstrumentFile();
    void loadInstrument (const juce::PluginDescription&, int slot);
    void checkMidiService();

    HummingbirdProcessor& processor;
    cb::LookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { this, 600 };

    cb::Root content;
    cb::AnimalTabs tabs;
    cb::Segmented modeSwitch { { "Live", "cb.mode.record" } };
    cb::InstrumentButton instrumentButton;
    cb::Button settingsButton;
    cb::MicButton micButton;

    std::unique_ptr<cb::LivePageBase> livePages[cb::numAnimals];
    std::unique_ptr<cb::RecordView> recordViews[cb::numAnimals];
    std::unique_ptr<pb::PresetBar> presetBar;   // Logik und Menü der Presets (Feld im Einstellungs-Popover)

    std::unique_ptr<juce::FileChooser> chooser;
    int animal = 0, frame = 0;
    bool recordMode = false, wasScanning = false, sizeRestored = false, midiHungShown = false;
    double startTime = 0.0;
    juce::Array<juce::PluginDescription> knownBeforeScan;
    juce::StringArray newlyFound;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HummingbirdEditor)
};
