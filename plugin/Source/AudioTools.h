#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

// Turns raw generated audio into a clean, DAW-ready sample.
namespace AudioTools
{
    // Cut to exactly loopSeconds, starting on the first transient, with click-free edges.
    juce::AudioBuffer<float> finishLoop (const juce::AudioBuffer<float>& audio, double sampleRate, double loopSeconds);

    // Trim leading silence and the silent tail, fade out, cap at maxSeconds.
    juce::AudioBuffer<float> finishOneShot (const juce::AudioBuffer<float>& audio, double sampleRate, double maxSeconds);

    // Root note of a tonal sound, e.g. "C#4"; empty for noisy or percussive sounds.
    juce::String detectNote (const juce::AudioBuffer<float>& audio, double sampleRate);

    bool writeWav24 (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate);
}
