#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <atomic>
#include <functional>
#include <memory>

// Finds newer releases on GitHub and installs them after Studio One closes.
// Every release manifest must carry a valid signature from the project's update key,
// and the installer must match the SHA-256 in that signed manifest, or nothing is installed.
// Windows only; on other platforms no update is ever offered.
class Updater
{
public:
    struct Info
    {
        bool available = false;
        juce::String version;
    };

    Updater();
    ~Updater();

    // Callbacks arrive on the message thread, and never after this object is destroyed.
    void checkAsync (std::function<void (Info)> callback);

    // Downloads and verifies the update, then starts a small helper that installs it once
    // Studio One has closed. closeHostNow: also close Studio One now (it asks to save first)
    // and reopen it when the update is installed.
    void installAsync (bool closeHostNow, std::function<void (bool ok, juce::String message)> callback);

    static juce::String currentVersion();
    static bool isScheduled();

private:
    void post (std::function<void()> fn);

    juce::ThreadPool pool { 1 };
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Updater)
};
