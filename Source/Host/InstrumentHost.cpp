#include "InstrumentHost.h"
#include "PbI18n.h"

namespace hb
{
InstrumentHost::InstrumentHost() : juce::Thread ("Hummingbird Instrumentsuche")
{
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());

    const auto dir = getDataDirectory();
    dir.createDirectory();
    listFile = dir.getChildFile ("Instruments.xml");
    pedalFile = dir.getChildFile ("ScanCrashList.txt");
    reloadList();
}

InstrumentHost::~InstrumentHost()
{
    signalThreadShouldExit();
    stopThread (20000);
    cancelPendingUpdate();
}

juce::File InstrumentHost::getDataDirectory()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Hummingbird");
}

void InstrumentHost::reloadList()
{
    if (isScanning())
        return;

    if (auto xml = juce::XmlDocument::parse (listFile))
        known.recreateFromXml (*xml);
}

void InstrumentHost::saveList()
{
    if (auto xml = known.createXml())
        xml->writeTo (listFile);
}

juce::Array<juce::PluginDescription> InstrumentHost::getInstruments() const
{
    juce::Array<juce::PluginDescription> result;

    for (const auto& d : known.getTypes())
        if (d.isInstrument && ! d.name.containsIgnoreCase ("Hummingbird"))
            result.add (d);

    std::sort (result.begin(), result.end(), [] (const auto& a, const auto& b)
    {
        const auto ma = a.manufacturerName.toLowerCase(), mb = b.manufacturerName.toLowerCase();
        return ma != mb ? ma < mb : a.name.toLowerCase() < b.name.toLowerCase();
    });

    return result;
}

juce::String InstrumentHost::getScanningName() const
{
    const juce::ScopedLock sl (nameLock);
    return scanningName;
}

void InstrumentHost::startScan()
{
    if (isScanning())
        return;

    scanProgress = 0.0f;
    startThread (juce::Thread::Priority::background);
}

void InstrumentHost::run()
{
    for (auto* format : formats.getFormats())
    {
        // Hummingbird selbst nicht untersuchen (würde sich im eigenen Prozess noch einmal laden)
        juce::PluginDirectoryScanner scanner (known, *format, format->getDefaultLocationsToSearch(), true, pedalFile, false);

        for (;;)
        {
            if (threadShouldExit())
                break;

            const auto next = scanner.getNextPluginFileThatWillBeScanned();
            {
                const juce::ScopedLock sl (nameLock);
                scanningName = juce::File (next).getFileNameWithoutExtension();
            }

            if (next.containsIgnoreCase ("Hummingbird"))
            {
                if (! scanner.skipNextFile())
                    break;
                continue;
            }

            juce::String name;
            const bool more = scanner.scanNextFile (true, name);
            scanProgress = scanner.getProgress();

            if (! more)
                break;
        }
    }

    saveList();
    scanProgress = 1.0f;
    triggerAsyncUpdate();
}

void InstrumentHost::handleAsyncUpdate()
{
    if (onScanFinished)
        onScanFinished();
}

bool InstrumentHost::describeFile (const juce::File& file, juce::PluginDescription& result, juce::String& error)
{
    juce::OwnedArray<juce::PluginDescription> found;

    for (auto* format : formats.getFormats())
        if (format->fileMightContainThisPluginType (file.getFullPathName()))
            known.scanAndAddFile (file.getFullPathName(), true, found, *format);

    saveList();

    for (auto* d : found)
    {
        if (d->isInstrument)
        {
            result = *d;
            return true;
        }
    }

    if (! found.isEmpty())
    {
        result = *found[0];   // kein Instrument laut Plugin - trotzdem erlauben (manche Sampler melden sich als Effekt)
        return true;
    }

    error = pb::tr ("hb.instrument.noPlugin", file.getFileName());
    return false;
}
}
