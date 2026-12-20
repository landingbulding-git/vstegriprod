#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <vector>

// Turns raw generated audio into a clean, DAW-ready sample.
namespace AudioTools
{
    // Cut to exactly loopSeconds, starting on the first transient, with click-free edges.
    juce::AudioBuffer<float> finishLoop (const juce::AudioBuffer<float>& audio, double sampleRate, double loopSeconds);

    // Trim leading silence and the silent tail, fade out, cap at maxSeconds.
    juce::AudioBuffer<float> finishOneShot (const juce::AudioBuffer<float>& audio, double sampleRate, double maxSeconds);

    // Pack mode: cut one long loop recording into up to `count` loops of loopSeconds each.
    // Each cut is snapped to the nearest drum hit, so tempo drift in the recording doesn't add up.
    // Silent parts are dropped.
    std::vector<juce::AudioBuffer<float>> splitLoops (const juce::AudioBuffer<float>& audio, double sampleRate,
                                                      double loopSeconds, int count);

    // Pack mode: split a recording of separate sounds at the silences between them.
    // Returns at most maxHits finished one-shots, in the order they were played.
    std::vector<juce::AudioBuffer<float>> splitHits (const juce::AudioBuffer<float>& audio, double sampleRate,
                                                     int maxHits, double maxSecondsEach);

    // Root note of a tonal sound, e.g. "C#4"; empty for noisy or percussive sounds.
    juce::String detectNote (const juce::AudioBuffer<float>& audio, double sampleRate);

    bool writeWav24 (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate);
}
