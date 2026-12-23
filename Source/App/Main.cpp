/*
    Hummingbird als eigenes Windows-Programm: Mikrofon -> Erkennung -> MIDI-Ausgang ("Critter Band").

    Läuft neben FL Studio (oder jeder anderen DAW) und verhält sich dort wie ein MIDI-Keyboard:
      Singen  -> Melodie (Kanal 1) und Akkorde (Kanal 2)
      Beatbox -> Drums (Kanal 10)

    Die Audio-Verarbeitung ist der HummingbirdProcessor (früher das Plugin), gehostet von einem AudioProcessorPlayer.
    Einstellungen und Zustand: %APPDATA%\Faderhaus\Critter Band\Critter Band.settings (beim ersten Start aus dem
    Ordner der Vorversion übernommen, siehe migrateOldSettings)
*/

#include <juce_audio_utils/juce_audio_utils.h>
#include "../PluginProcessor.h"
#include "../PluginEditor.h"
#include "MidiSender.h"
#include "AppServices.h"
#include "BinaryData.h"

using namespace juce;

namespace
{
    PropertiesFile::Options settingsOptions()
    {
        PropertiesFile::Options o;
        o.applicationName = "Critter Band";
        o.filenameSuffix = ".settings";
        o.folderName = "Faderhaus" + String (File::getSeparatorString()) + "Critter Band";
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat = PropertiesFile::storeAsXML;
        return o;
    }

    /** Einmaliger Umzug: gibt es noch keine Einstellungen unter dem neuen Namen, die der Vorversion (Hummingbird,
        dem alten App-Datenordner, Hummingbird.settings) übernehmen: Tier, Modus, Instrumente, Mikro, Fenster. */
    void migrateOldSettings()
    {
        const auto now = settingsOptions().getDefaultFile();
        if (now.existsAsFile())
            return;
        const auto old = File::getSpecialLocation (File::userApplicationDataDirectory)
                             .getChildFile ("Patchbay").getChildFile ("Hummingbird").getChildFile ("Hummingbird.settings");
        if (old.existsAsFile() && now.getParentDirectory().createDirectory())
            old.copyFileTo (now);
    }
}

//==============================================================================
/** Fenster mit dem Editor als Inhalt, ohne Windows-Titelleiste: die zeichnet der Editor selbst in der App-Farbe
    (wie der Faderhaus-Launcher). Rahmen, Schatten, Andocken, Aero-Snap und Snap-Layouts kommen weiter von Windows
    (findControlAtPoint). Frei größer ziehbar, nie kleiner als die Designgröße; Größe und Lage werden gespeichert. */
class HummingbirdWindow : public DocumentWindow
{
public:
    HummingbirdWindow (AudioProcessorEditor* editor, const String& savedState, std::function<void()> onClose)
        : DocumentWindow ("Critter Band", Colour (0xfff3f6fa), DocumentWindow::allButtons),
          closeCallback (std::move (onClose))
    {
       #if JUCE_LINUX
        setUsingNativeTitleBar (true);   // Verschieben, Knöpfe und Rahmen macht die Desktop-Umgebung
       #else
        setUsingNativeTitleBar (false);
        setTitleBarHeight (0);
       #endif
        // App-Icon "Trio" für Titelleiste und Taskleiste (sonst zeigt Windows das JUCE-Logo)
        setIcon (ImageCache::getFromMemory (HbFonts::critterbandicon256_png, HbFonts::critterbandicon256_pngSize));
        setContentOwned (editor, true);
        setResizable (true, false);
        setResizeLimits (HummingbirdEditor::minWidth, HummingbirdEditor::minHeight, 10000, 10000);
        if (savedState.isEmpty() || ! restoreWindowStateFromString (savedState)
            || getWidth() < HummingbirdEditor::minWidth || getHeight() < HummingbirdEditor::minHeight)
            centreWithSize (HummingbirdEditor::minWidth, HummingbirdEditor::minHeight);
        setVisible (true);
        if (auto* peer = getPeer())   // Fenster existiert jetzt: Icon auch direkt an Windows geben (Taskleiste)
            peer->setIcon (ImageCache::getFromMemory (HbFonts::critterbandicon256_png, HbFonts::critterbandicon256_pngSize));
    }

    void closeButtonPressed() override { if (closeCallback) closeCallback(); }

    /** Kein eigener JUCE-Rand: der Inhalt reicht bis an die Kante (Windows zeichnet Rahmen und Schatten). */
    BorderSize<int> getBorderThickness() const override { return {}; }

    /** Für Windows: wo man das Fenster zieht (Doppelklick = Maximieren) und wo die Fensterknöpfe liegen. */
    WindowControlKind findControlAtPoint (Point<float> pt) const override
    {
        auto* editor = dynamic_cast<HummingbirdEditor*> (getContentComponent());
        if (editor == nullptr || isKioskMode())
            return WindowControlKind::client;

        using Part = HummingbirdEditor::WindowPart;
        const auto part = editor->windowPartAt (pt.roundToInt() - editor->getPosition());
        if (part == Part::minimise) return WindowControlKind::minimise;
        if (part == Part::maximise) return WindowControlKind::maximise;
        if (part == Part::close)    return WindowControlKind::close;

        // oberer Rand (4 px, wie bei Windows 11): Größe ändern statt ziehen
        if (! isFullScreen() && pt.y < 4.0f)
            return pt.x < 4.0f ? WindowControlKind::sizeTopLeft
                 : pt.x > (float) getWidth() - 4.0f ? WindowControlKind::sizeTopRight
                                                    : WindowControlKind::sizeTop;

        return part == Part::caption ? WindowControlKind::caption : WindowControlKind::client;
    }

private:
    std::function<void()> closeCallback;
};

//==============================================================================
class HummingbirdApp : public JUCEApplication
{
public:
    HummingbirdApp()
    {
        PluginHostType::jucePlugInClientCurrentWrapperType = AudioProcessor::wrapperType_Standalone;
    }

    const String getApplicationName() override       { return "Critter Band"; }
    const String getApplicationVersion() override    { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override       { return false; }   // den MIDI-Port "Critter Band" gibt es nur einmal

    void initialise (const String&) override
    {
        migrateOldSettings();
        settings = std::make_unique<PropertiesFile> (settingsOptions());

        processor = std::make_unique<HummingbirdProcessor>();
        midiSender = std::make_unique<hb::MidiSender>();
        processor->setMidiSink (midiSender.get());
        midiSender->setTarget (settings->getValue ("midiTarget", hb::MidiSender::virtualTarget));

        services = std::make_unique<hb::AppServices> (hb::AppServices { deviceManager, *midiSender, *settings, {} });
        services->setMidiTarget = [this] (const String& target)
        {
            midiSender->setTarget (target);
            settings->setValue ("midiTarget", target);
            settings->saveIfNeeded();
        };
        hb::AppServices::set (services.get());

        // gespeicherter Zustand (Parameter, Notenspur, Instrument, Beatbox-Profil)
        MemoryBlock state;
        if (state.fromBase64Encoding (settings->getValue ("state")) && state.getSize() > 0)
            processor->setStateInformation (state.getData(), (int) state.getSize());

        // Audio: Mikrofon rein, Mithören/Vorhören raus
        const auto audioXml = settings->getXmlValue ("audioDevice");
        const auto error = deviceManager.initialise (2, 2, audioXml.get(), true);
        if (error.isNotEmpty())
            Logger::writeToLog ("Audio: " + error);

        player.setProcessor (processor.get());
        deviceManager.addAudioCallback (&player);

        window = std::make_unique<HummingbirdWindow> (processor->createEditorIfNeeded(), settings->getValue ("windowState"),
                                                      [this] { systemRequestedQuit(); });

        saver.callback = [this] { saveState(); };   // alle 20 s sichern (falls Windows das Programm hart beendet)
        saver.startTimer (20000);
    }

    void shutdown() override
    {
        saver.stopTimer();
        saveState();

        deviceManager.removeAudioCallback (&player);
        player.setProcessor (nullptr);

        // klingende Noten in der DAW beenden, bevor der Port verschwindet
        if (processor != nullptr)
            processor->setMidiSink (nullptr);
        if (midiSender != nullptr)
        {
            midiSender->sendAllNotesOff();
            Thread::sleep (60);
        }

        window = nullptr;
        hb::AppServices::set (nullptr);
        services = nullptr;
        processor = nullptr;
        midiSender = nullptr;
        deviceManager.closeAudioDevice();
        settings = nullptr;
    }

    void systemRequestedQuit() override              { quit(); }

    void anotherInstanceStarted (const String&) override
    {
        if (window != nullptr)
        {
            window->setMinimised (false);
            window->toFront (true);
        }
    }

private:
    void saveState()
    {
        if (settings == nullptr || processor == nullptr)
            return;

        MemoryBlock state;
        processor->getStateInformation (state);
        settings->setValue ("state", state.toBase64Encoding());

        if (window != nullptr)
            settings->setValue ("windowState", window->getWindowStateAsString());   // Größe und Lage

        if (auto xml = deviceManager.createStateXml())
            settings->setValue ("audioDevice", xml.get());

        settings->saveIfNeeded();
    }

    struct Saver : Timer
    {
        std::function<void()> callback;
        void timerCallback() override { if (callback) callback(); }
    };

    std::unique_ptr<PropertiesFile> settings;
    AudioDeviceManager deviceManager;
    AudioProcessorPlayer player;
    std::unique_ptr<HummingbirdProcessor> processor;
    std::unique_ptr<hb::MidiSender> midiSender;
    std::unique_ptr<hb::AppServices> services;
    std::unique_ptr<HummingbirdWindow> window;
    Saver saver;
};

juce::JUCEApplicationBase* juce_CreateApplication()
{
    return new HummingbirdApp();
}
