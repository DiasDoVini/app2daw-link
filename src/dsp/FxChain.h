#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>

namespace a2d
{

// RBJ-cookbook biquad, stereo, transposed direct form II. Coefficients are
// computed on the audio thread without allocation.
struct Biquad
{
    enum class Type { highPass, lowShelf, peak, highShelf };

    void set (Type type, double sr, double freq, double gainDb, double q);
    void reset() { z1 = { 0, 0 }; z2 = { 0, 0 }; }
    void process (float* const* ch, int numCh, int n) noexcept;
    double magnitudeAt (double freq, double sr) const noexcept;

    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    std::array<double, 2> z1 { 0, 0 }, z2 { 0, 0 };
};

struct FxParams
{
    bool  eqOn = true;
    float hpfFreq = 20.0f;
    float lowFreq = 100.0f,  lowGain = 0.0f;
    float lmFreq  = 400.0f,  lmGain  = 0.0f, lmQ = 1.0f;
    float hmFreq  = 3000.0f, hmGain  = 0.0f, hmQ = 1.0f;
    float highFreq = 10000.0f, highGain = 0.0f;

    bool  compOn = false;
    float compThresh = -18.0f, compRatio = 3.0f, compAttack = 10.0f, compRelease = 120.0f, compMakeup = 0.0f;

    bool  verbOn = false;
    float verbSize = 0.5f, verbDamp = 0.5f, verbWidth = 1.0f, verbMix = 0.25f;

    float width = 1.0f;      // 0 = mono, 1 = original, 2 = extra wide
    float boost = 0.0f;      // dB of drive into the limiter
    bool  limOn = true;
    float outGain = 0.0f;    // dB
};

class FxChain
{
public:
    void prepare (double sampleRate, int maxBlock);
    void reset();
    void process (juce::AudioBuffer<float>& buffer, const FxParams& p);

    // For the editor's EQ curve: combined magnitude (dB) at freq.
    float eqResponseDb (float freq) const;

    std::atomic<float> gainReductionDb { 0.0f }, limiterReductionDb { 0.0f };

private:
    void updateEq (const FxParams& p);

    double sr = 48000.0;
    std::array<Biquad, 5> eq; // hpf, low shelf, low-mid, high-mid, high shelf
    FxParams lastEq;
    bool eqDirty = true;

    // compressor (stereo-linked, feed-forward, soft knee)
    float compEnvDb = 0.0f;

    juce::Reverb reverb;
    juce::AudioBuffer<float> wetBuffer;

    // limiter: peak, instant attack with 1 ms lookahead, smooth release
    juce::AudioBuffer<float> lookahead;
    int lookaheadLen = 48, lookPos = 0;
    float limGain = 1.0f;

    juce::SmoothedValue<float> outSmoothed, driveSmoothed, widthSmoothed, mixSmoothed;

    // read by the UI thread for the curve
    mutable juce::SpinLock eqLock;
    std::array<Biquad, 5> eqForDisplay;
    std::atomic<bool> eqActiveForDisplay { true };
};

} // namespace a2d
