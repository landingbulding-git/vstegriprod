#include "AudioTools.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace AudioTools
{
static float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }

static float peakAt (const juce::AudioBuffer<float>& a, int i)
{
    float p = 0.0f;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        p = juce::jmax (p, std::abs (a.getSample (ch, i)));
    return p;
}

static float overallPeak (const juce::AudioBuffer<float>& a)
{
    float p = 0.0f;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        p = juce::jmax (p, a.getMagnitude (ch, 0, a.getNumSamples()));
    return p;
}

static int firstOnset (const juce::AudioBuffer<float>& a, float thresholdDb, int limit)
{
    const float threshold = overallPeak (a) * dbToGain (thresholdDb);
    limit = juce::jmin (limit, a.getNumSamples());
    for (int i = 0; i < limit; ++i)
        if (peakAt (a, i) > threshold)
            return i;
    return 0;
}

static juce::AudioBuffer<float> slice (const juce::AudioBuffer<float>& a, int start, int length)
{
    juce::AudioBuffer<float> out (juce::jmax (1, a.getNumChannels()), juce::jmax (1, length));
    out.clear();
    const int available = juce::jlimit (0, length, a.getNumSamples() - start);
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        if (available > 0)
            out.copyFrom (ch, 0, a, ch, start, available);
    return out;
}

static void fades (juce::AudioBuffer<float>& a, double sr, double inMs, double outMs)
{
    const int n = a.getNumSamples();
    const int nIn = juce::jmin (n, (int) (sr * inMs / 1000.0));
    const int nOut = juce::jmin (n, (int) (sr * outMs / 1000.0));
    if (nIn > 0)
        a.applyGainRamp (0, nIn, 0.0f, 1.0f);
    if (nOut > 0)
        a.applyGainRamp (n - nOut, nOut, 1.0f, 0.0f);
}

static void normalize (juce::AudioBuffer<float>& a, float peakDb = -1.0f)
{
    const float peak = overallPeak (a);
    if (peak > 1.0e-6f)
        a.applyGain (dbToGain (peakDb) / peak);
}

juce::AudioBuffer<float> finishLoop (const juce::AudioBuffer<float>& audio, double sr, double loopSeconds)
{
    const int n = juce::roundToInt (loopSeconds * sr);
    const int spare = audio.getNumSamples() - n;
    int start = 0;
    if (spare > 0)
        start = juce::jmin (firstOnset (audio, -30.0f, (int) (0.3 * sr)), spare);

    auto out = slice (audio, start, n);
    fades (out, sr, 2.0, 4.0);   // tiny fades stop clicks at the loop point
    normalize (out);
    return out;
}

juce::AudioBuffer<float> finishOneShot (const juce::AudioBuffer<float>& audio, double sr, double maxSeconds)
{
    const int start = juce::jmax (0, firstOnset (audio, -40.0f, audio.getNumSamples()) - (int) (0.002 * sr));

    const float peak = overallPeak (audio);
    const float tailThreshold = peak * dbToGain (-60.0f);
    int lastLoud = audio.getNumSamples() - 1;
    while (lastLoud > start && peakAt (audio, lastLoud) <= tailThreshold)
        --lastLoud;

    int end = juce::jmin (audio.getNumSamples(), lastLoud + (int) (0.05 * sr));
    end = juce::jmin (end, start + (int) (maxSeconds * sr));

    auto out = slice (audio, start, juce::jmax (1, end - start));
    fades (out, sr, 0.5, 20.0);
    normalize (out);
    return out;
}

//==============================================================================
// Pack mode
//==============================================================================

// RMS level of each block of `hop` samples, all channels together.
static std::vector<float> envelope (const juce::AudioBuffer<float>& a, int hop)
{
    const int frames = a.getNumSamples() / hop;
    const int channels = juce::jmax (1, a.getNumChannels());
    std::vector<float> env ((size_t) juce::jmax (0, frames), 0.0f);
    for (int f = 0; f < frames; ++f)
    {
        double sum = 0.0;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
        {
            const float* d = a.getReadPointer (ch, f * hop);
            for (int i = 0; i < hop; ++i)
                sum += (double) d[i] * d[i];
        }
        env[(size_t) f] = (float) std::sqrt (sum / ((double) hop * channels));
    }
    return env;
}

static float rms (const juce::AudioBuffer<float>& a)
{
    float r = 0.0f;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        r = juce::jmax (r, a.getRMSLevel (ch, 0, a.getNumSamples()));
    return r;
}

std::vector<juce::AudioBuffer<float>> splitLoops (const juce::AudioBuffer<float>& audio, double sr,
                                                  double loopSeconds, int count)
{
    std::vector<juce::AudioBuffer<float>> out;
    const int n = juce::roundToInt (loopSeconds * sr);
    const int total = audio.getNumSamples();
    if (n <= 0 || total < n / 2)
        return out;

    // Onset strength: how much louder each 5 ms block is than the one before.
    const int hop = juce::jmax (1, (int) (0.005 * sr));
    const auto env = envelope (audio, hop);
    std::vector<float> flux (env.size(), 0.0f);
    float maxFlux = 0.0f;
    for (size_t f = 1; f < env.size(); ++f)
    {
        flux[f] = juce::jmax (0.0f, env[f] - env[f - 1]);
        maxFlux = juce::jmax (maxFlux, flux[f]);
    }

    // Snap a cut to the strongest hit within 40 ms of where the grid says it should be.
    auto snap = [&] (int nominal)
    {
        const int centre = nominal / hop;
        const int window = juce::jmax (1, (int) (0.04 * sr) / hop);
        int best = -1;
        float bestValue = maxFlux * 0.3f;
        for (int f = juce::jmax (1, centre - window); f <= juce::jmin ((int) flux.size() - 1, centre + window); ++f)
            if (flux[(size_t) f] > bestValue)
            {
                best = f;
                bestValue = flux[(size_t) f];
            }
        if (best < 0)
            return nominal;

        // Find where the hit starts inside that block, to the sample.
        const int from = juce::jmax (0, (best - 1) * hop);
        const int to = juce::jmin (total, (best + 1) * hop);
        float localPeak = 0.0f;
        for (int i = from; i < to; ++i)
            localPeak = juce::jmax (localPeak, peakAt (audio, i));
        for (int i = from; i < to; ++i)
            if (peakAt (audio, i) >= localPeak * 0.25f)
                return juce::jmax (0, i - (int) (0.001 * sr));
        return nominal;
    };

    const float silent = overallPeak (audio) * dbToGain (-40.0f);
    int cut = juce::jmin (firstOnset (audio, -30.0f, (int) (0.3 * sr)), juce::jmax (0, total - n));

    for (int k = 0; k < count; ++k)
    {
        if (k > 0)
            cut = snap (cut + n);   // follow the recording's own timing
        if (cut + (int) (n * 0.9) > total)
            break;   // not enough audio left for a whole loop

        auto part = slice (audio, cut, n);
        if (rms (part) < silent)
            continue;
        fades (part, sr, 2.0, 4.0);
        normalize (part);
        out.push_back (std::move (part));
    }
    return out;
}

std::vector<juce::AudioBuffer<float>> splitHits (const juce::AudioBuffer<float>& audio, double sr,
                                                 int maxHits, double maxSecondsEach)
{
    std::vector<juce::AudioBuffer<float>> out;
    const int hop = juce::jmax (1, (int) (0.01 * sr));
    const auto env = envelope (audio, hop);
    if (env.empty())
        return out;

    const float peak = *std::max_element (env.begin(), env.end());
    if (peak <= 1.0e-6f)
        return out;
    const float threshold = peak * dbToGain (-40.0f);

    struct Region { int start, end; float loudest; };
    std::vector<Region> regions;

    // Find the stretches that are louder than the silence between sounds.
    for (int f = 0; f < (int) env.size(); ++f)
    {
        if (env[(size_t) f] <= threshold)
            continue;
        if (! regions.empty() && f - regions.back().end <= (int) (0.15 * sr) / hop)
        {
            // A gap under 150 ms is part of the same sound.
            regions.back().end = f + 1;
            regions.back().loudest = juce::jmax (regions.back().loudest, env[(size_t) f]);
        }
        else
        {
            regions.push_back ({ f, f + 1, env[(size_t) f] });
        }
    }

    // Drop clicks and quiet noise.
    const int minFrames = juce::jmax (1, (int) (0.03 * sr) / hop);
    regions.erase (std::remove_if (regions.begin(), regions.end(), [&] (const Region& r)
    {
        return r.end - r.start < minFrames || r.loudest < peak * dbToGain (-25.0f);
    }), regions.end());

    // Too many? Keep the loudest ones, in playing order.
    if ((int) regions.size() > maxHits)
    {
        std::sort (regions.begin(), regions.end(), [] (const Region& a, const Region& b) { return a.loudest > b.loudest; });
        regions.resize ((size_t) maxHits);
        std::sort (regions.begin(), regions.end(), [] (const Region& a, const Region& b) { return a.start < b.start; });
    }

    for (size_t i = 0; i < regions.size(); ++i)
    {
        const int start = juce::jmax (0, regions[i].start * hop - (int) (0.01 * sr));
        int end = juce::jmin (audio.getNumSamples(), regions[i].end * hop + (int) (0.3 * sr));
        if (i + 1 < regions.size())
            end = juce::jmin (end, regions[i + 1].start * hop - (int) (0.01 * sr));
        if (end - start < (int) (0.02 * sr))
            continue;
        out.push_back (finishOneShot (slice (audio, start, end - start), sr, maxSecondsEach));
    }
    return out;
}

//==============================================================================
// Pitch detection: YIN on a few frames of the mono signal.
static double yinFrame (const float* x, int frame, double sr, double fMin, double fMax)
{
    const int tauMin = (int) (sr / fMax);
    const int tauMax = juce::jmin (frame / 2, (int) (sr / fMin));
    std::vector<double> d ((size_t) tauMax + 1, 0.0);

    for (int tau = 1; tau <= tauMax; ++tau)
    {
        double sum = 0.0;
        for (int i = 0; i < frame - tauMax; ++i)
        {
            const double diff = x[i] - x[i + tau];
            sum += diff * diff;
        }
        d[(size_t) tau] = sum;
    }

    // Cumulative mean normalized difference
    double running = 0.0;
    std::vector<double> cmnd ((size_t) tauMax + 1, 1.0);
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        running += d[(size_t) tau];
        cmnd[(size_t) tau] = running > 0.0 ? d[(size_t) tau] * tau / running : 1.0;
    }

    for (int tau = juce::jmax (2, tauMin); tau < tauMax; ++tau)
    {
        if (cmnd[(size_t) tau] < 0.15)
        {
            while (tau + 1 < tauMax && cmnd[(size_t) tau + 1] < cmnd[(size_t) tau])
                ++tau;
            // Parabolic interpolation for sub-sample accuracy
            const double a = cmnd[(size_t) tau - 1], b = cmnd[(size_t) tau], c = cmnd[(size_t) tau + 1];
            const double denom = a - 2.0 * b + c;
            const double shift = std::abs (denom) > 1.0e-12 ? 0.5 * (a - c) / denom : 0.0;
            return sr / (tau + shift);
        }
    }
    return 0.0;   // unvoiced
}

juce::String detectNote (const juce::AudioBuffer<float>& audio, double sr)
{
    const int frame = 2048;
    const int length = juce::jmin (audio.getNumSamples(), (int) (sr * 1.5));
    if (length < frame * 2)
        return {};

    std::vector<float> mono ((size_t) length, 0.0f);
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        for (int i = 0; i < length; ++i)
            mono[(size_t) i] += audio.getSample (ch, i) / (float) audio.getNumChannels();

    std::vector<double> pitches;
    int frames = 0;
    for (int pos = (int) (0.03 * sr); pos + frame <= length; pos += frame / 2, ++frames)
    {
        const double f = yinFrame (mono.data() + pos, frame, sr, 65.0, 2100.0);
        if (f > 0.0)
            pitches.push_back (f);
    }
    if (frames == 0 || (double) pitches.size() / frames < 0.3)
        return {};

    std::nth_element (pitches.begin(), pitches.begin() + (long) pitches.size() / 2, pitches.end());
    const double hz = pitches[pitches.size() / 2];
    const int midi = juce::roundToInt (69.0 + 12.0 * std::log2 (hz / 440.0));
    if (midi < 0 || midi > 127)
        return {};
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (names[midi % 12]) + juce::String (midi / 12 - 1);
}

//==============================================================================
bool writeWav24 (const juce::File& file, const juce::AudioBuffer<float>& audio, double sr)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream> (file);
    if (! stream->openedOk())
        return false;

    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (
        wav.createWriterFor (stream.get(), sr, (unsigned int) audio.getNumChannels(), 24, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();   // the writer owns the stream now
    return writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}
}
