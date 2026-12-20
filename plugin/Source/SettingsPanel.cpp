#include "SettingsPanel.h"
#include "KeyStore.h"

static const juce::Colour panelColour { 0xf020232a };
static const juce::Colour textColour { 0xffe6e6e6 };
static const juce::Colour dimColour { 0xff8a8f98 };

SettingsPanel::SettingsPanel (Generator& g) : generator (g)
{
    heading.setText ("Settings: API keys", juce::dontSendNotification);
    heading.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
    claudeLabel.setText ("Claude API key", juce::dontSendNotification);
    stabilityLabel.setText ("Stability AI API key", juce::dontSendNotification);
    help.setText ("Get keys at console.anthropic.com (API Keys) and platform.stability.ai (API Keys).\n"
                  "They are stored encrypted for your Windows user only, never in songs or presets. "
                  "Tip: set a monthly spending limit on both accounts.",
                  juce::dontSendNotification);
    help.setJustificationType (juce::Justification::topLeft);

    for (auto* l : { &heading, &claudeLabel, &stabilityLabel, &claudeHint, &stabilityHint, &help, &status })
    {
        l->setColour (juce::Label::textColourId, l == &help || l == &claudeHint || l == &stabilityHint ? dimColour : textColour);
        addAndMakeVisible (*l);
    }
    status.setJustificationType (juce::Justification::topLeft);

    for (auto* box : { &claudeBox, &stabilityBox })
    {
        box->setPasswordCharacter ((juce::juce_wchar) 0x2022);   // dots, never the key itself
        box->setPopupMenuEnabled (true);                         // right-click > Paste
        box->setTextToShowWhenEmpty ("paste key here", dimColour);
        addAndMakeVisible (*box);
    }

    saveButton.onClick = [this] { save(); };
    testButton.onClick = [this] { test(); };
    removeButton.onClick = [this] { removeKeys(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    for (auto* b : { &saveButton, &testButton, &removeButton, &closeButton })
        addAndMakeVisible (*b);

    refresh();
}

void SettingsPanel::refresh()
{
    const auto keys = KeyStore::load();
    claudeHint.setText (keys.claude.isEmpty() ? "not set" : KeyStore::mask (keys.claude), juce::dontSendNotification);
    stabilityHint.setText (keys.stability.isEmpty() ? "not set" : KeyStore::mask (keys.stability), juce::dontSendNotification);
    claudeBox.clear();
    stabilityBox.clear();
}

void SettingsPanel::save()
{
    auto keys = KeyStore::load();
    // Only replace a key if something new was pasted, so you can update one key at a time.
    const auto newClaude = claudeBox.getText().trim();
    const auto newStability = stabilityBox.getText().trim();
    if (newClaude.isNotEmpty())
        keys.claude = newClaude;
    if (newStability.isNotEmpty())
        keys.stability = newStability;

    if (newClaude.isEmpty() && newStability.isEmpty())
    {
        status.setText ("Paste a key first.", juce::dontSendNotification);
        return;
    }
    if (! KeyStore::save (keys))
    {
        status.setText ("Could not save the keys.", juce::dontSendNotification);
        return;
    }
    refresh();
    status.setText ("Saved. Testing...", juce::dontSendNotification);
    test();
}

void SettingsPanel::test()
{
    status.setText ("Testing keys...", juce::dontSendNotification);
    juce::Component::SafePointer<SettingsPanel> safe (this);
    generator.testKeysAsync ([safe] (bool, bool, juce::String message)
    {
        if (safe != nullptr)
            safe->status.setText (message, juce::dontSendNotification);
    });
}

void SettingsPanel::removeKeys()
{
    KeyStore::clear();
    refresh();
    status.setText ("Keys removed from this computer.", juce::dontSendNotification);
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.5f));
    g.setColour (panelColour);
    g.fillRoundedRectangle (getLocalBounds().reduced (40, 30).toFloat(), 8.0f);
}

void SettingsPanel::resized()
{
    auto area = getLocalBounds().reduced (40, 30).reduced (20, 16);
    heading.setBounds (area.removeFromTop (28));
    area.removeFromTop (8);

    auto row = [&area] (juce::Label& label, juce::TextEditor& box, juce::Label& hint)
    {
        auto r = area.removeFromTop (28);
        label.setBounds (r.removeFromLeft (150));
        hint.setBounds (r.removeFromRight (150));
        r.removeFromRight (8);
        box.setBounds (r);
        area.removeFromTop (8);
    };
    row (claudeLabel, claudeBox, claudeHint);
    row (stabilityLabel, stabilityBox, stabilityHint);

    auto buttons = area.removeFromTop (28);
    saveButton.setBounds (buttons.removeFromLeft (100));
    buttons.removeFromLeft (8);
    testButton.setBounds (buttons.removeFromLeft (100));
    buttons.removeFromLeft (8);
    removeButton.setBounds (buttons.removeFromLeft (110));
    closeButton.setBounds (buttons.removeFromRight (80));
    area.removeFromTop (10);

    status.setBounds (area.removeFromTop (44));
    help.setBounds (area);
}
