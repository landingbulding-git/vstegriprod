#include "CloudApi.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace CloudApi
{
static const char* claudeModel = "claude-opus-5-5";
static const char* anthropicVersion = "2026-10-21";
static const char* stabilityModel = "stable-audio-3";

//==============================================================================
// HTTP helper. Never logs headers or bodies, so keys can't leak into logs.
struct HttpResponse
{
    int status = 0;
    juce::MemoryBlock body;
    bool connected = false;

    juce::var json() const { return juce::JSON::parse (body.toString()); }
};

static HttpResponse request (const juce::String& url, const juce::String& headers,
                             const juce::MemoryBlock* postData, int timeoutMs)
{
    HttpResponse r;
    juce::URL u (url);
    if (postData != nullptr)
        u = u.withPOSTData (*postData);

    juce::WebInputStream stream (u, postData != nullptr);
    stream.withExtraHeaders (headers)
          .withConnectionTimeout (timeoutMs)
          .withNumRedirectsToFollow (0);

    if (! stream.connect (nullptr))
        return r;

    r.connected = true;
    r.status = stream.getStatusCode();
    stream.readIntoMemoryBlock (r.body);
    return r;
}

//==============================================================================
// Claude: turn the user's words into a recipe
//==============================================================================
static const char* systemPrompt = R"(You turn a music producer's description of a sample into a recipe for Stability AI's Stable Audio 3.0 text-to-audio model. The result is a sample to use in a DAW: a loop or a one-shot.

How to write model_prompt for Stable Audio 3.0:
- Start with a tag: "TrackType: Instrument" for a loop of one instrument or a drum/percussion loop, "TrackType: Music" for a loop of several instruments together, "TrackType: SFX" for one-shots, hits, risers, impacts, foley and transitions.
- Then one or two descriptive sentences. For instruments and loops: genre or style reference, the instruments and how they are played, mood, and production character (e.g. "dusty", "tape saturated", "dry", "wide stereo"). For loops also say it is a seamless loop and include the tempo as "<n> BPM".
- For one-shots and effects: the source (object, instrument or synth), the action and how long it rings or decays (e.g. "single hit, fast decay"), and the mic/room/processing character. Ask for a single sound, not a sequence.
- Keep it under about 60 words, instrumental only, no intelligible vocals.

Example: "TrackType: Instrument, a dirty lo-fi hip hop drum loop with dusty boom bap kick and snare, swung hi-hats and heavy vinyl crackle, warm tape saturation, seamless loop, 92 BPM"

Rules:
- kind: use the plugin's mode if it is "loop" or "oneshot". If it is "auto", decide from the words: beats, grooves, drum patterns, basslines, chord progressions and arps are loops; hits, kicks, snares, stabs, bells, impacts, risers, whooshes and FX are one-shots.
- bpm: a tempo written in the request wins; otherwise use the host tempo; otherwise 120. 0 for one-shots.
- bars: use the requested bars if given (non-zero); otherwise 4 for drum loops and 2 for melodic loops. 0 for one-shots.
- seconds (one-shots only): long enough for the natural tail: about 0.5-1.5 s for drum hits, 2-4 s for bells, plucks and stabs, 4-10 s for risers, impacts and atmospheres. Never more than the maximum length given.
- name: a short snake_case file name describing the sound, 2-4 words, no BPM or key.)";

static juce::var prop (const char* type, const char* description)
{
    juce::DynamicObject::Ptr p = new juce::DynamicObject();
    p->setProperty ("type", type);
    p->setProperty ("description", description);
    return juce::var (p.get());
}

static juce::var recipeSchema()
{
    juce::DynamicObject::Ptr props = new juce::DynamicObject();

    juce::DynamicObject::Ptr kind = new juce::DynamicObject();
    kind->setProperty ("type", "string");
    kind->setProperty ("enum", juce::Array<juce::var> { "loop", "oneshot" });
    props->setProperty ("kind", juce::var (kind.get()));
    props->setProperty ("model_prompt", prop ("string", "Prompt for Stable Audio 3.0"));
    props->setProperty ("bpm", prop ("number", "Tempo for loops; 0 for one-shots"));
    props->setProperty ("bars", prop ("integer", "Loop length in 4/4 bars (1, 2, 4 or 8); 0 for one-shots"));
    props->setProperty ("seconds", prop ("number", "One-shot length in seconds; 0 for loops"));
    props->setProperty ("name", prop ("string", "Short snake_case file name"));

    juce::DynamicObject::Ptr schema = new juce::DynamicObject();
    schema->setProperty ("type", "object");
    schema->setProperty ("properties", juce::var (props.get()));
    schema->setProperty ("required", juce::Array<juce::var> { "kind", "model_prompt", "bpm", "bars", "seconds", "name" });
    schema->setProperty ("additionalProperties", false);
    return juce::var (schema.get());
}

static juce::String claudeHeaders (const juce::String& key)
{
    return "Content-Type: application/json\r\n"
           "x-api-key: " + key + "\r\n"
           "anthropic-version: " + juce::String (anthropicVersion) + "\r\n";
}

static juce::String claudeError (const HttpResponse& r)
{
    if (! r.connected)
        return "could not reach the Claude API";
    if (r.status == 401)
        return "Claude API key is invalid";
    const auto msg = r.json()["error"]["message"].toString();
    return "Claude API error " + juce::String (r.status) + (msg.isNotEmpty() ? ": " + msg : juce::String());
}

static juce::String snakeName (const juce::String& s)
{
    juce::String out;
    const auto lower = s.toLowerCase();
    for (int i = 0; i < lower.length(); ++i)
    {
        const auto c = lower[i];
        out << (juce::CharacterFunctions::isLetterOrDigit (c) ? juce::String::charToString (c) : juce::String ("_"));
    }
    while (out.contains ("__"))
        out = out.replace ("__", "_");
    out = out.trimCharactersAtStart ("_").trimCharactersAtEnd ("_").substring (0, 40);
    return out.isEmpty() ? juce::String ("sample") : out;
}

static Recipe fallbackRecipe (const juce::String& prompt, const juce::String& mode, double hostBpm)
{
    const auto text = prompt.toLowerCase();
    const juce::StringArray loopWords { "loop", "beat", "groove", "pattern", "break", "bassline", "progression", "arp" };
    bool isLoop = false;
    for (auto& w : loopWords)
        isLoop = isLoop || text.contains (w);

    Recipe r;
    r.kind = (mode == "loop" || mode == "oneshot") ? mode : (isLoop ? "loop" : "oneshot");
    r.modelPrompt = prompt;

    // A tempo written in the text, e.g. "92 bpm".
    const auto idx = text.indexOf ("bpm");
    double textBpm = 0.0;
    if (idx > 0)
    {
        auto before = text.substring (0, idx).trimEnd();
        int start = before.length();
        while (start > 0 && (juce::CharacterFunctions::isDigit (before[start - 1]) || before[start - 1] == '.'))
            --start;
        textBpm = before.substring (start).getDoubleValue();
    }
    r.bpm = r.kind == "loop" ? (textBpm > 0 ? textBpm : (hostBpm > 0 ? hostBpm : 120.0)) : 0.0;
    r.bars = r.kind == "loop" ? 4 : 0;
    r.seconds = r.kind == "loop" ? 0.0 : 2.0;

    juce::StringArray words;
    words.addTokens (text.retainCharacters ("abcdefghijklmnopqrstuvwxyz "), " ", "");
    words.removeEmptyStrings();
    while (words.size() > 3)
        words.remove (3);
    r.name = snakeName (words.joinIntoString ("_"));
    return r;
}

// The plugin's explicit settings always win over what the model chose.
static void enforce (Recipe& r, const juce::String& mode, double hostBpm, int bars, double maxOneShot)
{
    if (mode == "loop" || mode == "oneshot")
        r.kind = mode;
    if (r.kind != "loop" && r.kind != "oneshot")
        r.kind = "oneshot";

    if (r.kind == "loop")
    {
        if (bars > 0)
            r.bars = bars;
        if (r.bars != 1 && r.bars != 2 && r.bars != 4 && r.bars != 8)
            r.bars = 4;
        if (r.bpm < 40.0 || r.bpm > 250.0)
            r.bpm = hostBpm > 0.0 ? hostBpm : 120.0;
        if (! r.modelPrompt.containsIgnoreCase ("bpm"))
            r.modelPrompt << ", " << juce::roundToInt (r.bpm) << " BPM";
        r.seconds = 0.0;
    }
    else
    {
        r.bpm = 0.0;
        r.bars = 0;
        if (r.seconds <= 0.0)
            r.seconds = 2.0;
        r.seconds = juce::jmin (r.seconds, maxOneShot);
    }
    if (r.modelPrompt.trim().isEmpty())
        r.modelPrompt = "sample";
    r.name = snakeName (r.name);
}

RecipeResult makeRecipe (const juce::String& claudeKey, const juce::String& prompt, const juce::String& mode,
                         double hostBpm, int bars, double maxOneShotSeconds)
{
    RecipeResult result;

    if (claudeKey.isEmpty())
    {
        result.note = "no Claude key";
    }
    else
    {
        juce::DynamicObject::Ptr req = new juce::DynamicObject();
        req->setProperty ("request", prompt);
        req->setProperty ("mode", mode);
        req->setProperty ("host_bpm", hostBpm);
        req->setProperty ("requested_bars", bars);
        req->setProperty ("max_length_seconds", maxOneShotSeconds);

        juce::DynamicObject::Ptr message = new juce::DynamicObject();
        message->setProperty ("role", "user");
        message->setProperty ("content", juce::JSON::toString (juce::var (req.get()), true));

        juce::DynamicObject::Ptr format = new juce::DynamicObject();
        format->setProperty ("type", "json_schema");
        format->setProperty ("schema", recipeSchema());
        juce::DynamicObject::Ptr outputConfig = new juce::DynamicObject();
        outputConfig->setProperty ("format", juce::var (format.get()));
        outputConfig->setProperty ("effort", "low");   // a quick, small task: keep it fast and cheap

        juce::DynamicObject::Ptr body = new juce::DynamicObject();
        body->setProperty ("model", claudeModel);
        body->setProperty ("max_tokens", 8000);
        body->setProperty ("system", systemPrompt);
        body->setProperty ("messages", juce::Array<juce::var> { juce::var (message.get()) });
        body->setProperty ("output_config", juce::var (outputConfig.get()));

        const auto json = juce::JSON::toString (juce::var (body.get()), true);
        const juce::MemoryBlock post (json.toRawUTF8(), json.getNumBytesAsUTF8());
        const auto r = request ("https://api.anthropic.com/v1/messages", claudeHeaders (claudeKey), &post, 90000);

        if (r.status == 200)
        {
            const auto response = r.json();
            if (response["stop_reason"].toString() == "refusal")
            {
                result.note = "Claude declined this prompt";
            }
            else if (auto* blocks = response["content"].getArray())
            {
                for (const auto& block : *blocks)
                {
                    if (block["type"].toString() != "text")
                        continue;
                    const auto parsed = juce::JSON::parse (block["text"].toString());
                    if (parsed.isObject())
                    {
                        Recipe recipe;
                        recipe.kind = parsed["kind"].toString();
                        recipe.modelPrompt = parsed["model_prompt"].toString();
                        recipe.name = parsed["name"].toString();
                        recipe.bpm = (double) parsed["bpm"];
                        recipe.bars = (int) parsed["bars"];
                        recipe.seconds = (double) parsed["seconds"];
                        result.recipe = recipe;
                        result.fromClaude = true;
                    }
                    break;
                }
                if (! result.fromClaude)
                    result.note = "Claude returned no recipe";
            }
        }
        else
        {
            result.note = claudeError (r);
        }
    }

    if (! result.fromClaude)
        result.recipe = fallbackRecipe (prompt, mode, hostBpm);
    enforce (result.recipe, mode, hostBpm, bars, maxOneShotSeconds);
    return result;
}

//==============================================================================
// Stability AI: text-to-audio (async: start, then poll for the result)
//==============================================================================
static juce::String stabilityHeaders (const juce::String& key, const juce::String& extra = {})
{
    return "Authorization: Bearer " + key + "\r\n"
           "stability-client-id: promptsampler\r\n" + extra;
}

static juce::String stabilityError (const HttpResponse& r)
{
    if (! r.connected)
        return "Could not reach Stability AI. Check the internet connection.";
    if (r.status == 401)
        return "Stability API key is invalid. Check it in Settings.";
    if (r.status == 402)
        return "Not enough Stability credits. Top up at platform.stability.ai.";

    const auto response = r.json();
    const auto name = response["name"].toString();
    juce::StringArray errors;
    if (auto* arr = response["errors"].getArray())
        for (auto& e : *arr)
            errors.add (e.toString());
    const auto text = errors.joinIntoString ("; ");

    if (name == "content_moderation")
        return "Stability's content filter blocked this prompt (you were not charged).";
    if (text.containsIgnoreCase ("credit"))
        return "Not enough Stability credits. Top up at platform.stability.ai.";
    if (r.status == 429)
        return "Too many requests to Stability. Wait a minute and try again.";
    return "Stability error " + juce::String (r.status) + (text.isNotEmpty() ? ": " + text : name.isNotEmpty() ? ": " + name : juce::String());
}

static void addFormField (juce::MemoryOutputStream& out, const juce::String& boundary,
                          const juce::String& name, const juce::String& value)
{
    out << "--" << boundary << "\r\n"
        << "Content-Disposition: form-data; name=\"" << name << "\"\r\n\r\n"
        << value << "\r\n";
}

AudioResult generateAudio (const juce::String& stabilityKey, const juce::String& prompt, double seconds,
                           juce::uint32 seed, const std::atomic<bool>& cancel)
{
    AudioResult result;
    seconds = juce::jlimit (1.0, 380.0, seconds);

    // Build multipart/form-data by hand so we control exactly what is sent.
    const auto boundary = "----PromptSampler" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64());
    juce::MemoryOutputStream form;
    addFormField (form, boundary, "prompt", prompt);
    addFormField (form, boundary, "model", stabilityModel);
    addFormField (form, boundary, "duration", juce::String (seconds, 2));
    addFormField (form, boundary, "seed", juce::String ((juce::int64) seed));
    addFormField (form, boundary, "output_format", "wav");
    form << "--" << boundary << "--\r\n";
    const auto post = form.getMemoryBlock();

    const auto start = request ("https://api.stability.ai/v2beta/audio/stable-audio/text-to-audio",
                                stabilityHeaders (stabilityKey,
                                                  "Accept: application/json\r\n"
                                                  "Content-Type: multipart/form-data; boundary=" + boundary + "\r\n"),
                                &post, 60000);
    if (start.status != 202 && start.status != 200)
    {
        result.error = stabilityError (start);
        return result;
    }

    const auto id = start.json()["id"].toString();
    if (id.isEmpty())
    {
        result.error = "Stability returned no generation id.";
        return result;
    }

    const auto deadline = juce::Time::getMillisecondCounter() + 10u * 60u * 1000u;
    while (juce::Time::getMillisecondCounter() < deadline)
    {
        for (int i = 0; i < 20 && ! cancel.load(); ++i)
            juce::Thread::sleep (100);   // 2 s between polls, but react quickly to cancel
        if (cancel.load())
        {
            result.error = "Cancelled.";
            return result;
        }

        const auto poll = request ("https://api.stability.ai/v2beta/audio/results/" + id,
                                   stabilityHeaders (stabilityKey, "Accept: audio/*\r\n"), nullptr, 120000);
        if (poll.status == 202)
            continue;
        if (poll.status != 200)
        {
            result.error = stabilityError (poll);
            return result;
        }

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader (
            wav.createReaderFor (new juce::MemoryInputStream (poll.body, true), true));
        if (reader == nullptr || reader->lengthInSamples <= 0)
        {
            result.error = "Could not read the audio Stability returned.";
            return result;
        }

        result.sampleRate = reader->sampleRate;
        result.audio.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&result.audio, 0, (int) reader->lengthInSamples, 0, true, true);
        return result;
    }

    result.error = "Stability did not finish within 10 minutes.";
    return result;
}

//==============================================================================
juce::String testClaudeKey (const juce::String& key, bool& ok)
{
    ok = false;
    if (key.isEmpty())
        return "Claude: no key";
    const auto r = request ("https://api.anthropic.com/v1/models?limit=1", claudeHeaders (key), nullptr, 20000);
    ok = r.status == 200;
    return ok ? juce::String ("Claude: key works") : "Claude: " + claudeError (r);
}

juce::String testStabilityKey (const juce::String& key, bool& ok)
{
    ok = false;
    if (key.isEmpty())
        return "Stability: no key";
    const auto r = request ("https://api.stability.ai/v1/user/balance",
                            stabilityHeaders (key, "Accept: application/json\r\n"), nullptr, 20000);
    ok = r.status == 200;
    if (! ok)
        return "Stability: " + stabilityError (r);
    const auto credits = (double) r.json()["credits"];
    return "Stability: key works, " + juce::String (credits, 1) + " credits (about "
           + juce::String ((int) (credits / 8.0)) + " samples)";
}
}
