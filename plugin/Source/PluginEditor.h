#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "SettingsPanel.h"

// Shows the selected sample. Drag it onto a Studio One track to use it like any sample.
class WaveformView : public juce::Component,
                     private juce::ChangeListener
{
public:
    explicit WaveformView (juce::AudioFormatManager& formatManager);
    ~WaveformView() override;

    void setFile (const juce::File& file);
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { repaint(); }

    juce::AudioThumbnailCache cache { 8 };
    juce::AudioThumbnail thumbnail;
    juce::File file;
    bool dragging = false;
};

class PromptSamplerEditor : public juce::AudioProcessorEditor,
                            public juce::DragAndDropContainer,
                            private juce::ListBoxModel,
                            private juce::ChangeListener,
                            private juce::Timer
{
public:
    explicit PromptSamplerEditor (PromptSamplerProcessor&);
    ~PromptSamplerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Lets history rows be dragged out of the plugin as WAV files.
    bool shouldDropFilesWhenDraggedExternally (const juce::DragAndDropTarget::SourceDetails&,
                                               juce::StringArray& files, bool& canMoveFiles) override;

private:
    // ListBoxModel
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void startGeneration();
    void setBusy (bool busy, const juce::String& status);
    void refreshFromProcessor();
    void showSettings (bool show);
    void updateKeyWarning();
    void showUpdateMenu();
    void startUpdate (bool closeHostNow);

    PromptSamplerProcessor& proc;

    juce::Label title, bpmLabel, statusLabel;
    juce::TextEditor promptBox;
    juce::ComboBox modeBox, barsBox, variationsBox, packBox;
    juce::TextButton generateButton { "Generate" }, playButton { "Play" }, settingsButton { "Settings" },
                     openFolderButton { "Open folder" }, updateButton { "Update" };
    WaveformView waveform;
    juce::ListBox historyList { "History", this };
    SettingsPanel settings;

    juce::String updateVersion;
    bool busy = false;
    int dots = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PromptSamplerEditor)
};
