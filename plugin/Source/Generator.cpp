#include "Generator.h"
#include "AudioTools.h"
#include "CloudApi.h"
#include "KeyStore.h"

static constexpr double maxOneShotSeconds = 30.0;

Generator::Generator() = default;

Generator::~Generator()
{
    alive->store (false);
    cancel = true;
    pool.removeAllJobs (true, 10000);
}

juce::File Generator::outputFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("PromptSampler");
}

void Generator::postToMessageThread (std::function<void()> fn)
{
    std::weak_ptr<std::atomic<bool>> weak = alive;
    juce::MessageManager::callAsync ([weak, fn = std::move (fn)]
    {
        if (auto a = weak.lock())
            if (a->load())
                fn();
    });
}

static void appendHistory (const GeneratedItem& item, const juce::String& prompt, const juce::String& modelPrompt,
                           bool fromClaude, juce::uint32 seed)
{
    juce::DynamicObject::Ptr o = new juce::DynamicObject();
    o->setProperty ("path", item.path);
    o->setProperty ("name", item.name);
    o->setProperty ("kind", item.kind);
    o->setProperty ("seconds", item.seconds);
    o->setProperty ("bpm", item.bpm);
    o->setProperty ("bars", item.bars);
    o->setProperty ("note", item.note);
    o->setProperty ("seed", (juce::int64) seed);
    o->setProperty ("prompt", prompt);
    o->setProperty ("model_prompt", modelPrompt);
    o->setProperty ("recipe_source", fromClaude ? "claude" : "fallback");
    o->setProperty ("time", juce::Time::getCurrentTime().toISO8601 (true));

    auto file = Generator::outputFolder().getChildFile ("history.jsonl");
    file.appendText (juce::JSON::toString (juce::var (o.get()), true) + "\n", false, false, "\n");
}

void Generator::generateAsync (const GenerateRequest& request, GenerateCallback callback)
{
    busy = true;
    cancel = false;

    pool.addJob ([this, request, callback]
    {
        const auto keys = KeyStore::load();
        if (keys.stability.isEmpty())
        {
            busy = false;
            postToMessageThread ([callback]
            {
                callback (false, "Add your API keys first: click Settings.", {});
            });
            return;
        }

        // 1. Recipe from Claude (or a simple fallback)
        const auto recipeResult = CloudApi::makeRecipe (keys.claude, request.prompt, request.mode,
                                                        request.hostBpm, request.bars, maxOneShotSeconds);
        const auto& recipe = recipeResult.recipe;
        const bool isLoop = recipe.kind == "loop";
        const double length = isLoop ? recipe.bars * 240.0 / recipe.bpm : recipe.seconds;
        const double requestSeconds = length + 0.5;   // spare audio so we can start on the first transient

        // 2. Audio from Stability, all takes in parallel
        const int takes = juce::jlimit (1, 4, request.variations);
        std::vector<CloudApi::AudioResult> results ((size_t) takes);
        std::vector<juce::uint32> seeds ((size_t) takes);
        juce::WaitableEvent done;
        std::atomic<int> remaining { takes };

        for (int i = 0; i < takes; ++i)
        {
            seeds[(size_t) i] = (juce::uint32) juce::Random::getSystemRandom().nextInt (0x7ffffffe) + 1u;
            pool.addJob ([&, i]
            {
                results[(size_t) i] = CloudApi::generateAudio (keys.stability, recipe.modelPrompt, requestSeconds,
                                                               seeds[(size_t) i], cancel);
                if (--remaining == 0)
                    done.signal();
            });
        }
        done.wait (-1);

        // 3. Clean up and save
        const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d_%H%M%S");
        juce::Array<GeneratedItem> items;
        juce::String firstError;

        for (int i = 0; i < takes; ++i)
        {
            auto& r = results[(size_t) i];
            if (! r.ok())
            {
                if (firstError.isEmpty())
                    firstError = r.error;
                continue;
            }

            GeneratedItem item;
            item.kind = recipe.kind;
            item.bpm = recipe.bpm;
            item.bars = recipe.bars;

            juce::AudioBuffer<float> finished;
            juce::String fname = recipe.name;
            if (isLoop)
            {
                finished = AudioTools::finishLoop (r.audio, r.sampleRate, length);
                fname << "_" << juce::roundToInt (recipe.bpm) << "bpm_" << recipe.bars << "bar";
            }
            else
            {
                finished = AudioTools::finishOneShot (r.audio, r.sampleRate, length);
                item.note = AudioTools::detectNote (finished, r.sampleRate);
                if (item.note.isNotEmpty())
                    fname << "_" << item.note.replace ("#", "s");
            }
            fname << "_" << stamp << (takes > 1 ? "_v" + juce::String (i + 1) : juce::String()) << ".wav";

            const auto file = outputFolder().getChildFile (fname);
            if (! AudioTools::writeWav24 (file, finished, r.sampleRate))
            {
                if (firstError.isEmpty())
                    firstError = "Could not save " + file.getFullPathName();
                continue;
            }

            item.path = file.getFullPathName();
            item.name = fname;
            item.seconds = finished.getNumSamples() / r.sampleRate;
            items.add (item);
            appendHistory (item, request.prompt, recipe.modelPrompt, recipeResult.fromClaude, seeds[(size_t) i]);
        }

        juce::String message;
        if (items.isEmpty())
            message = firstError.isNotEmpty() ? firstError : juce::String ("No audio was generated.");
        else
        {
            message = "Done: " + juce::String (items.size()) + (items.size() == 1 ? " sample" : " samples");
            if (! recipeResult.fromClaude)
                message << " (Claude not used: " << recipeResult.note << ")";
            if (firstError.isNotEmpty())
                message << ". Some takes failed: " << firstError;
        }

        busy = false;
        const bool ok = ! items.isEmpty();
        postToMessageThread ([callback, ok, message, items] { callback (ok, message, items); });
    });
}

void Generator::testKeysAsync (TestCallback callback)
{
    pool.addJob ([this, callback]
    {
        const auto keys = KeyStore::load();
        bool claudeOk = false, stabilityOk = false;
        const auto claudeMsg = CloudApi::testClaudeKey (keys.claude, claudeOk);
        const auto stabilityMsg = CloudApi::testStabilityKey (keys.stability, stabilityOk);
        const auto message = claudeMsg + "\n" + stabilityMsg;
        postToMessageThread ([callback, claudeOk, stabilityOk, message] { callback (claudeOk, stabilityOk, message); });
    });
}
