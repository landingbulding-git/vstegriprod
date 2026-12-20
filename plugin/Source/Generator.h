#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <memory>

// One generated sample.
struct GeneratedItem
{
    juce::String path, name, kind, note;
    double seconds = 0.0, bpm = 0.0;
    int bars = 0;
};

struct GenerateRequest
{
    juce::String prompt;
    juce::String mode = "auto";     // auto | loop | oneshot
    double hostBpm = 0.0;
    int bars = 0;                   // 0 = let Claude decide
    int variations = 1;
    int pack = 1;                   // >1: one paid generation is cut into this many loops or one-shots
};

// Runs the whole pipeline (Claude recipe -> Stability audio -> clean-up -> WAV) on background
// threads. Callbacks arrive on the message thread, and never after this object is destroyed.
class Generator
{
public:
    using GenerateCallback = std::function<void (bool ok, juce::String message, juce::Array<GeneratedItem> items)>;
    using TestCallback = std::function<void (bool claudeOk, bool stabilityOk, juce::String message)>;

    Generator();
    ~Generator();

    void generateAsync (const GenerateRequest& request, GenerateCallback callback);
    void testKeysAsync (TestCallback callback);
    bool isBusy() const { return busy.load(); }

    static juce::File outputFolder();

private:
    void postToMessageThread (std::function<void()> fn);

    juce::ThreadPool pool { 6 };
    std::atomic<bool> busy { false };
    std::atomic<bool> cancel { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Generator)
};
