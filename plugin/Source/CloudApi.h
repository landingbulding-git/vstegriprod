#pragma once

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>

// Direct HTTPS calls to Claude (prompt -> recipe) and Stability AI (recipe -> audio).
// All functions block, so call them from a background thread only.
namespace CloudApi
{
    struct Recipe
    {
        juce::String kind;          // "loop" | "oneshot"
        juce::String modelPrompt;
        juce::String name;
        double bpm = 0.0;
        int bars = 0;
        double seconds = 0.0;
    };

    struct RecipeResult
    {
        Recipe recipe;
        bool fromClaude = false;
        juce::String note;          // why Claude wasn't used, if it wasn't
    };

    RecipeResult makeRecipe (const juce::String& claudeKey, const juce::String& prompt, const juce::String& mode,
                             double hostBpm, int bars, double maxOneShotSeconds);

    struct AudioResult
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 0.0;
        juce::String error;
        bool ok() const { return error.isEmpty() && audio.getNumSamples() > 0; }
    };

    AudioResult generateAudio (const juce::String& stabilityKey, const juce::String& prompt, double seconds,
                               juce::uint32 seed, const std::atomic<bool>& cancel);

    // Key checks for the Settings panel. Return a short human-readable status.
    juce::String testClaudeKey (const juce::String& key, bool& ok);
    juce::String testStabilityKey (const juce::String& key, bool& ok);
}
