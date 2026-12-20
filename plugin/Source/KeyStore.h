#pragma once

#include <juce_core/juce_core.h>

// Stores the user's API keys encrypted with Windows DPAPI in
// %APPDATA%\PromptSampler\keys.dat. Only the same Windows user on the same PC can
// decrypt them. Keys are never written to plugin state, song files or logs.
namespace KeyStore
{
    struct Keys
    {
        juce::String claude;
        juce::String stability;
    };

    Keys load();
    bool save (const Keys& keys);
    void clear();

    // "....abcd" style hint for showing that a key is saved, without revealing it.
    juce::String mask (const juce::String& key);
}
