#pragma once

/* Eigenes Fenster für die Oberfläche des geladenen Instruments. */

#include <juce_audio_processors/juce_audio_processors.h>
#include "DesignSystem.h"

class InstrumentWindow : public juce::DocumentWindow
{
public:
    InstrumentWindow (juce::AudioPluginInstance& plugin, std::function<void()> onCloseRequested)
        : DocumentWindow (plugin.getName() + " - Hummingbird", juce::Colours::black,
                          DocumentWindow::closeButton | DocumentWindow::minimiseButton),
          onClose (std::move (onCloseRequested))
    {
        setUsingNativeTitleBar (true);

        juce::AudioProcessorEditor* editor = plugin.hasEditor() ? plugin.createEditorAndMakeActive() : nullptr;
        if (editor == nullptr)
            editor = new juce::GenericAudioProcessorEditor (plugin);

        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        setTopLeftPosition (120, 120);
        setVisible (true);
        ds::updateTitleBar (*this);
    }

    ~InstrumentWindow() override
    {
        clearContentComponent();
    }

    void closeButtonPressed() override
    {
        if (onClose)
            onClose();
    }

private:
    std::function<void()> onClose;
};
