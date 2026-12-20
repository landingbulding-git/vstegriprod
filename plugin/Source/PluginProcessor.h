#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "Generator.h"
#include "Updater.h"

// An instrument plugin: generates samples with Claude + Stability AI, previews them,
// and plays the selected sample from MIDI (root note C3 = MIDI 60).
class PromptSamplerProcessor : public juce::AudioProcessor,
                               public juce::ChangeBroadcaster
{
public:
    PromptSamplerProcessor();
    ~PromptSamplerProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- used by the editor (message thread) ---
    void generate (const GenerateRequest& request, std::function<void (bool, juce::String)> done);
    void selectSample (const juce::File& file);
    juce::File getSelectedSample() const { return selectedFile; }
    const juce::StringArray& getHistory() const { return history; }

    void togglePreview();
    bool isPreviewing() const { return previewing.load(); }

    double getHostBpm() const { return hostBpm.load(); }

    Generator generator;
    Updater updater;
    juce::AudioFormatManager formatManager;
    juce::String lastPrompt;

private:
    bool loadIntoSampler (const juce::File& file);
    void callOnMessageThread (std::function<void()> fn);   // skipped if the plugin is gone by then

    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    juce::Synthesiser synth;
    juce::StringArray history;   // newest first
    juce::File selectedFile;

    juce::CriticalSection previewLock;
    juce::AudioBuffer<float> previewBuffer;   // resampled to the host rate
    int previewPos = 0;
    std::atomic<bool> previewing { false };

    std::atomic<double> hostBpm { 0.0 };
    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PromptSamplerProcessor)
};
