#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <memory>

// One generated sample, as returned by the engine.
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
    juce::String quality = "fast";  // fast | hq
    double hostBpm = 0.0;
    int bars = 0;                   // 0 = let the engine decide
    int variations = 1;
};

// Talks to the local Python engine over HTTP (http://127.0.0.1:7861).
// Network calls run on a background thread; callbacks arrive on the message thread.
class EngineClient
{
public:
    using GenerateCallback = std::function<void (bool ok, juce::String message, juce::Array<GeneratedItem> items)>;
    using HealthCallback = std::function<void (bool running)>;

    EngineClient();
    ~EngineClient();

    void generateAsync (const GenerateRequest& request, GenerateCallback callback);
    void checkHealthAsync (HealthCallback callback);
    bool isBusy() const { return busy.load(); }

    // Starts the engine using the path that setup_engine.ps1 wrote to %APPDATA%\PromptSampler\engine_path.txt.
    static bool launchEngine();

    static constexpr int port = 7861;

private:
    static juce::String baseUrl();
    void cancelAll();

    juce::ThreadPool pool { 2 };
    juce::CriticalSection streamLock;
    juce::WebInputStream* activeStream = nullptr;
    std::atomic<bool> busy { false };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EngineClient)
};
