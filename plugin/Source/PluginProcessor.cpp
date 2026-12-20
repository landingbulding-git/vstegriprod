#include "PluginProcessor.h"
#include "PluginEditor.h"

static constexpr int maxHistory = 200;
static constexpr int rootNote = 60;   // C3 in Studio One's naming

PromptSamplerProcessor::PromptSamplerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formatManager.registerBasicFormats();
    for (int i = 0; i < 16; ++i)
        synth.addVoice (new juce::SamplerVoice());
}

PromptSamplerProcessor::~PromptSamplerProcessor()
{
    alive->store (false);
}

void PromptSamplerProcessor::callOnMessageThread (std::function<void()> fn)
{
    std::weak_ptr<std::atomic<bool>> weak = alive;
    juce::MessageManager::callAsync ([weak, fn = std::move (fn)]
    {
        if (auto a = weak.lock())
            if (a->load())
                fn();
    });
}

bool PromptSamplerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void PromptSamplerProcessor::prepareToPlay (double sampleRate, int)
{
    const bool rateChanged = sampleRate != currentSampleRate;
    currentSampleRate = sampleRate;
    synth.setCurrentPlaybackSampleRate (sampleRate);

    if (rateChanged && selectedFile.existsAsFile())
    {
        auto file = selectedFile;
        callOnMessageThread ([this, file] { loadIntoSampler (file); });
    }
}

void PromptSamplerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    if (auto* playHead = getPlayHead())
        if (auto position = playHead->getPosition())
            if (auto bpm = position->getBpm())
                hostBpm = *bpm;

    synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());

    if (previewing.load())
    {
        const juce::ScopedTryLock sl (previewLock);
        if (sl.isLocked())
        {
            const int remaining = previewBuffer.getNumSamples() - previewPos;
            const int n = juce::jmin (remaining, buffer.getNumSamples());
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {
                const int src = juce::jmin (ch, previewBuffer.getNumChannels() - 1);
                if (src >= 0 && n > 0)
                    buffer.addFrom (ch, 0, previewBuffer, src, previewPos, n);
            }
            previewPos += juce::jmax (0, n);
            if (previewPos >= previewBuffer.getNumSamples())
                previewing = false;
        }
    }
}

bool PromptSamplerProcessor::loadIntoSampler (const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
        return false;

    // Sampler: whole keyboard, original pitch on the root note.
    juce::BigInteger notes;
    notes.setRange (0, 128, true);
    const double maxSeconds = (double) reader->lengthInSamples / reader->sampleRate + 1.0;
    synth.clearSounds();
    synth.addSound (new juce::SamplerSound (file.getFileName(), *reader, notes, rootNote, 0.001, 0.05, maxSeconds));

    // Preview buffer, resampled to the host rate so it plays at the right pitch.
    const int numIn = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> original ((int) reader->numChannels, numIn + 16);   // padding: the interpolator reads ahead
    original.clear();
    reader->read (&original, 0, numIn, 0, true, true);

    const double ratio = reader->sampleRate / currentSampleRate;
    const int numOut = (int) std::ceil (numIn / ratio);
    juce::AudioBuffer<float> resampled (original.getNumChannels(), numOut);
    for (int ch = 0; ch < original.getNumChannels(); ++ch)
    {
        juce::LagrangeInterpolator interp;
        interp.process (ratio, original.getReadPointer (ch), resampled.getWritePointer (ch), numOut);
    }

    {
        const juce::ScopedLock sl (previewLock);
        previewing = false;
        previewBuffer = std::move (resampled);
        previewPos = 0;
    }
    return true;
}

void PromptSamplerProcessor::selectSample (const juce::File& file)
{
    if (! file.existsAsFile() || ! loadIntoSampler (file))
        return;
    selectedFile = file;
    sendChangeMessage();
}

void PromptSamplerProcessor::togglePreview()
{
    const juce::ScopedLock sl (previewLock);
    if (previewing.load())
    {
        previewing = false;
    }
    else if (previewBuffer.getNumSamples() > 0)
    {
        previewPos = 0;
        previewing = true;
    }
}

void PromptSamplerProcessor::generate (const GenerateRequest& request, std::function<void (bool, juce::String)> done)
{
    lastPrompt = request.prompt;
    generator.generateAsync (request, [this, done] (bool ok, juce::String message, juce::Array<GeneratedItem> items)
    {
        // Runs on the message thread, and only while this processor is alive.
        for (int i = items.size(); --i >= 0;)
            history.insert (0, items[i].path);
        history.removeDuplicates (false);
        while (history.size() > maxHistory)
            history.remove (history.size() - 1);

        if (ok)
            selectSample (juce::File (items.getFirst().path));
        sendChangeMessage();

        if (done)
            done (ok, message);
    });
}

juce::AudioProcessorEditor* PromptSamplerProcessor::createEditor()
{
    return new PromptSamplerEditor (*this);
}

void PromptSamplerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree state ("PromptSamplerState");
    state.setProperty ("selected", selectedFile.getFullPathName(), nullptr);
    state.setProperty ("prompt", lastPrompt, nullptr);
    for (const auto& path : history)
    {
        juce::ValueTree item ("Item");
        item.setProperty ("path", path, nullptr);
        state.appendChild (item, nullptr);
    }
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void PromptSamplerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;
    auto state = juce::ValueTree::fromXml (*xml);
    if (! state.hasType ("PromptSamplerState"))
        return;

    lastPrompt = state["prompt"].toString();
    history.clear();
    for (const auto& item : state)
    {
        const auto path = item["path"].toString();
        if (juce::File (path).existsAsFile())
            history.add (path);
    }

    const juce::File selected (state["selected"].toString());
    callOnMessageThread ([this, selected]
    {
        selectSample (selected);
        sendChangeMessage();
    });
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PromptSamplerProcessor();
}
