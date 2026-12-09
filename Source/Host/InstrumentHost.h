#pragma once

/*
    Instrument-Liste: findet VST3-Instrumente in den üblichen Ordnern
    (%LOCALAPPDATA%\Programs\Common\VST3 und C:\Program Files\Common Files\VST3).

    Gesucht wird auf einem Hintergrund-Thread. Stürzt ein Plugin beim Untersuchen ab, merkt sich die
    Datei ScanCrashList.txt ("Dead Man's Pedal") das Plugin und überspringt es beim nächsten Mal.
    Die gefundene Liste liegt in %APPDATA%\Hummingbird\Instruments.xml und wird von allen
    Hummingbird-Instanzen geteilt.
*/

#include <juce_audio_processors/juce_audio_processors.h>

namespace hb
{
class InstrumentHost : private juce::Thread,
                       private juce::AsyncUpdater
{
public:
    InstrumentHost();
    ~InstrumentHost() override;

    juce::AudioPluginFormatManager& getFormats() noexcept   { return formats; }

    /** Alle bekannten Instrumente (ohne Hummingbird selbst), nach Hersteller sortiert. */
    juce::Array<juce::PluginDescription> getInstruments() const;

    /** Liste von der Platte neu lesen (z.B. hat eine andere Instanz gesucht). */
    void reloadList();

    void startScan();
    bool isScanning() const noexcept                          { return isThreadRunning(); }
    float getScanProgress() const noexcept                    { return scanProgress; }
    juce::String getScanningName() const;

    /** Message-Thread: Suche beendet. */
    std::function<void()> onScanFinished;

    /** Beschreibung zu einer Datei (für "Datei wählen..."). Message-Thread. */
    bool describeFile (const juce::File&, juce::PluginDescription& result, juce::String& error);

    static juce::File getDataDirectory();

private:
    void run() override;
    void handleAsyncUpdate() override;
    void saveList();

    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;
    juce::File listFile, pedalFile;

    std::atomic<float> scanProgress { 0.0f };
    mutable juce::CriticalSection nameLock;
    juce::String scanningName;
};
}
