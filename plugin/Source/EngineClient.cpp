#include "EngineClient.h"

EngineClient::EngineClient() = default;

EngineClient::~EngineClient()
{
    alive->store (false);
    cancelAll();
    pool.removeAllJobs (true, 10000);
}

juce::String EngineClient::baseUrl()
{
    return "http://127.0.0.1:" + juce::String (port);
}

void EngineClient::cancelAll()
{
    const juce::ScopedLock sl (streamLock);
    if (activeStream != nullptr)
        activeStream->cancel();
}

static void postToMessageThread (std::shared_ptr<std::atomic<bool>> alive, std::function<void()> fn)
{
    std::weak_ptr<std::atomic<bool>> weak = alive;
    juce::MessageManager::callAsync ([weak, fn = std::move (fn)]
    {
        if (auto a = weak.lock())
            if (a->load())
                fn();
    });
}

void EngineClient::generateAsync (const GenerateRequest& request, GenerateCallback callback)
{
    busy = true;

    juce::DynamicObject::Ptr body = new juce::DynamicObject();
    body->setProperty ("prompt", request.prompt);
    body->setProperty ("mode", request.mode);
    body->setProperty ("quality", request.quality);
    body->setProperty ("variations", request.variations);
    if (request.hostBpm > 0.0)
        body->setProperty ("host_bpm", request.hostBpm);
    if (request.bars > 0)
        body->setProperty ("bars", request.bars);
    const auto json = juce::JSON::toString (juce::var (body.get()), true);

    pool.addJob ([this, json, callback]
    {
        bool ok = false;
        juce::String message;
        juce::Array<GeneratedItem> items;

        juce::WebInputStream stream (juce::URL (baseUrl() + "/generate").withPOSTData (json), true);
        stream.withExtraHeaders ("Content-Type: application/json")
              .withConnectionTimeout (15 * 60 * 1000)   // HQ generation on a small GPU can take minutes
              .withNumRedirectsToFollow (0);

        {
            const juce::ScopedLock sl (streamLock);
            activeStream = &stream;
        }

        if (! stream.connect (nullptr))
        {
            message = "Engine not running. Click \"Start engine\" and wait until it says it is ready.";
        }
        else
        {
            const auto status = stream.getStatusCode();
            const auto response = juce::JSON::parse (stream.readEntireStreamAsString());

            if (status == 200)
            {
                if (auto* arr = response["items"].getArray())
                {
                    for (const auto& v : *arr)
                    {
                        GeneratedItem item;
                        item.path    = v["path"].toString();
                        item.name    = v["name"].toString();
                        item.kind    = v["kind"].toString();
                        item.note    = v["note"].isVoid() || v["note"].isUndefined() ? juce::String() : v["note"].toString();
                        item.seconds = (double) v["seconds"];
                        item.bpm     = (double) v["bpm"];
                        item.bars    = (int) v["bars"];
                        if (item.note == "null")
                            item.note = {};
                        items.add (item);
                    }
                }
                ok = ! items.isEmpty();
                const auto elapsed = (double) response["elapsed"];
                message = ok ? "Done in " + juce::String (elapsed, 1) + " s"
                             + (response["recipe_source"].toString() == "fallback" ? " (Claude unavailable, used your words directly)" : "")
                             : "The engine returned no audio.";
            }
            else
            {
                auto detail = response["detail"].toString();
                message = "Engine error " + juce::String (status) + (detail.isNotEmpty() ? ": " + detail : "");
            }
        }

        {
            const juce::ScopedLock sl (streamLock);
            activeStream = nullptr;
        }
        busy = false;

        postToMessageThread (alive, [callback, ok, message, items] { callback (ok, message, items); });
    });
}

void EngineClient::checkHealthAsync (HealthCallback callback)
{
    pool.addJob ([this, callback]
    {
        int status = 0;
        auto stream = juce::URL (baseUrl() + "/health")
                          .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                  .withConnectionTimeoutMs (1500)
                                                  .withStatusCode (&status));
        const bool running = stream != nullptr && status == 200;
        postToMessageThread (alive, [callback, running] { callback (running); });
    });
}

bool EngineClient::launchEngine()
{
    auto pathFile = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                        .getChildFile ("PromptSampler")
                        .getChildFile ("engine_path.txt");

    if (! pathFile.existsAsFile())
        return false;

    juce::File script (pathFile.loadFileAsString().trim());
    return script.existsAsFile() && script.startAsProcess();
}
