#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Generator.h"

// Overlay where the user pastes their own API keys. Keys are saved encrypted (KeyStore) and
// never shown again in full: the fields start empty and only a "saved (....abcd)" hint is shown.
class SettingsPanel : public juce::Component
{
public:
    explicit SettingsPanel (Generator& generator);

    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();

    std::function<void()> onClose;

private:
    void save();
    void test();
    void removeKeys();

    Generator& generator;
    juce::Label heading, claudeLabel, stabilityLabel, claudeHint, stabilityHint, help, status;
    juce::TextEditor claudeBox, stabilityBox;
    juce::TextButton saveButton { "Save keys" }, testButton { "Test keys" }, removeButton { "Remove keys" },
                     closeButton { "Close" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsPanel)
};
