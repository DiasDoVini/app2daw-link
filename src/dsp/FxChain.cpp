#include "FxChain.h"

#include <cmath>
#include <complex>

namespace a2d
{

//==============================================================================
void Biquad::set (Type type, double sampleRate, double freq, double gainDb, double q)
{
    freq = juce::jlimit (10.0, sampleRate * 0.45, freq);
    q = juce::jmax (0.05, q);

    const double w0 = juce::MathConstants<double>::twoPi * freq / sampleRate;
    const double cw = std::cos (w0), sw = std::sin (w0);
    const double A = std::pow (10.0, gainDb / 40.0);
    double a0 = 1, alpha = sw / (2.0 * q);

    switch (type)
    {
        case Type::highPass:
            b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
            a0 = 1 + alpha;    a1 = -2 * cw;   a2 = 1 - alpha;
            break;

        case Type::peak:
            b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
            break;

        case Type::lowShelf:
        {
            const double sa = 2 * std::sqrt (A) * (sw / 2 * std::sqrt (2.0));
            b0 = A * ((A + 1) - (A - 1) * cw + sa);
            b1 = 2 * A * ((A - 1) - (A + 1) * cw);
            b2 = A * ((A + 1) - (A - 1) * cw - sa);
            a0 = (A + 1) + (A - 1) * cw + sa;
            a1 = -2 * ((A - 1) + (A + 1) * cw);
            a2 = (A + 1) + (A - 1) * cw - sa;
            break;
        }

        case Type::highShelf:
        {
            const double sa = 2 * std::sqrt (A) * (sw / 2 * std::sqrt (2.0));
            b0 = A * ((A + 1) + (A - 1) * cw + sa);
            b1 = -2 * A * ((A - 1) + (A + 1) * cw);
            b2 = A * ((A + 1) + (A - 1) * cw - sa);
            a0 = (A + 1) - (A - 1) * cw + sa;
            a1 = 2 * ((A - 1) - (A + 1) * cw);
            a2 = (A + 1) - (A - 1) * cw - sa;
            break;
        }
    }

    b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
}

void Biquad::process (float* const* ch, int numCh, int n) noexcept
{
    for (int c = 0; c < juce::jmin (numCh, 2); ++c)
    {
        auto* x = ch[c];
        double s1 = z1[(size_t) c], s2 = z2[(size_t) c];
        for (int i = 0; i < n; ++i)
        {
            const double in = x[i];
            const double out = b0 * in + s1;
            s1 = b1 * in - a1 * out + s2;
            s2 = b2 * in - a2 * out;
            x[i] = (float) out;
        }
        // flush denormals
        z1[(size_t) c] = std::abs (s1) < 1e-20 ? 0.0 : s1;
        z2[(size_t) c] = std::abs (s2) < 1e-20 ? 0.0 : s2;
    }
}

double Biquad::magnitudeAt (double freq, double sampleRate) const noexcept
{
    const double w = juce::MathConstants<double>::twoPi * freq / sampleRate;
    const std::complex<double> z1c = std::polar (1.0, -w), z2c = std::polar (1.0, -2 * w);
    const auto num = b0 + b1 * z1c + b2 * z2c;
    const auto den = 1.0 + a1 * z1c + a2 * z2c;
    return std::abs (num / den);
}

//==============================================================================
void FxChain::prepare (double sampleRate, int maxBlock)
{
    sr = sampleRate;
    wetBuffer.setSize (2, maxBlock, false, true, true);

    lookaheadLen = juce::jmax (1, juce::roundToInt (0.001 * sr));
    lookahead.setSize (2, lookaheadLen);

    for (auto* s : { &outSmoothed, &driveSmoothed, &widthSmoothed, &mixSmoothed })
        s->reset (sr, 0.05);

    juce::Reverb::Parameters rp;
    reverb.setSampleRate (sr);
    reverb.setParameters (rp);

    eqDirty = true;
    reset();
}

void FxChain::reset()
{
    for (auto& b : eq) b.reset();
    compEnvDb = 0.0f;
    reverb.reset();
    lookahead.clear();
    lookPos = 0;
    limGain = 1.0f;
}

void FxChain::updateEq (const FxParams& p)
{
    const bool changed = eqDirty
        || p.hpfFreq != lastEq.hpfFreq || p.lowFreq != lastEq.lowFreq || p.lowGain != lastEq.lowGain
        || p.lmFreq != lastEq.lmFreq || p.lmGain != lastEq.lmGain || p.lmQ != lastEq.lmQ
        || p.hmFreq != lastEq.hmFreq || p.hmGain != lastEq.hmGain || p.hmQ != lastEq.hmQ
        || p.highFreq != lastEq.highFreq || p.highGain != lastEq.highGain;

    if (! changed) return;

    eq[0].set (Biquad::Type::highPass,  sr, p.hpfFreq, 0.0, 0.7071);
    eq[1].set (Biquad::Type::lowShelf,  sr, p.lowFreq, p.lowGain, 0.7071);
    eq[2].set (Biquad::Type::peak,      sr, p.lmFreq,  p.lmGain, p.lmQ);
    eq[3].set (Biquad::Type::peak,      sr, p.hmFreq,  p.hmGain, p.hmQ);
    eq[4].set (Biquad::Type::highShelf, sr, p.highFreq, p.highGain, 0.7071);

    {
        const juce::SpinLock::ScopedTryLockType l (eqLock);
        if (l.isLocked())
            eqForDisplay = eq;
        else
            return; // try again next block
    }

    lastEq = p;
    eqDirty = false;
}

float FxChain::eqResponseDb (float freq) const
{
    if (! eqActiveForDisplay.load()) return 0.0f;
    double mag = 1.0;
    {
        const juce::SpinLock::ScopedLockType l (eqLock);
        for (auto& b : eqForDisplay)
            mag *= b.magnitudeAt (freq, sr);
    }
    return (float) juce::Decibels::gainToDecibels (mag, -60.0);
}

void FxChain::process (juce::AudioBuffer<float>& buffer, const FxParams& p)
{
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (2, buffer.getNumChannels());
    if (numCh < 2 || n == 0) return;

    auto* L = buffer.getWritePointer (0);
    auto* R = buffer.getWritePointer (1);

    // ---- EQ --------------------------------------------------------------
    eqActiveForDisplay = p.eqOn;
    if (p.eqOn)
    {
        updateEq (p);
        auto chans = buffer.getArrayOfWritePointers();
        for (auto& b : eq)
            b.process (chans, numCh, n);
    }

    // ---- Compressor ------------------------------------------------------
    if (p.compOn)
    {
        const float knee = 6.0f;
        const float slope = 1.0f - 1.0f / juce::jmax (1.0f, p.compRatio);
        const float att = std::exp (-1.0f / (0.001f * juce::jmax (0.05f, p.compAttack) * (float) sr));
        const float rel = std::exp (-1.0f / (0.001f * juce::jmax (5.0f, p.compRelease) * (float) sr));
        const float makeup = juce::Decibels::decibelsToGain (p.compMakeup);
        float maxGr = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            const float peak = juce::jmax (std::abs (L[i]), std::abs (R[i]));
            const float lvl = juce::Decibels::gainToDecibels (peak, -120.0f);
            const float over = lvl - p.compThresh;

            float gr = 0.0f; // dB of reduction wanted (positive)
            if (over > knee * 0.5f)       gr = slope * over;
            else if (over > -knee * 0.5f) gr = slope * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);

            const float coeff = gr > compEnvDb ? att : rel;
            compEnvDb = gr + coeff * (compEnvDb - gr);
            maxGr = juce::jmax (maxGr, compEnvDb);

            const float g = juce::Decibels::decibelsToGain (-compEnvDb) * makeup;
            L[i] *= g;
            R[i] *= g;
        }
        gainReductionDb = maxGr;
    }
    else
    {
        compEnvDb = 0.0f;
        gainReductionDb = 0.0f;
    }

    // ---- Ambience (reverb) -----------------------------------------------
    mixSmoothed.setTargetValue (p.verbOn ? p.verbMix : 0.0f);
    if (p.verbOn || mixSmoothed.isSmoothing())
    {
        juce::Reverb::Parameters rp;
        rp.roomSize = p.verbSize;
        rp.damping = p.verbDamp;
        rp.width = p.verbWidth;
        rp.wetLevel = 1.0f / 3.0f; // juce::Reverb scales wet by 3
        rp.dryLevel = 0.0f;
        reverb.setParameters (rp);

        wetBuffer.copyFrom (0, 0, L, n);
        wetBuffer.copyFrom (1, 0, R, n);
        reverb.processStereo (wetBuffer.getWritePointer (0), wetBuffer.getWritePointer (1), n);

        const auto* wl = wetBuffer.getReadPointer (0);
        const auto* wr = wetBuffer.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float mix = mixSmoothed.getNextValue();
            const float dry = 1.0f - 0.5f * mix;
            L[i] = L[i] * dry + wl[i] * mix;
            R[i] = R[i] * dry + wr[i] * mix;
        }
    }
    else
    {
        reverb.reset();
    }

    // ---- Stereo width ----------------------------------------------------
    widthSmoothed.setTargetValue (p.width);
    if (std::abs (p.width - 1.0f) > 1.0e-4f || widthSmoothed.isSmoothing())
    {
        for (int i = 0; i < n; ++i)
        {
            const float w = widthSmoothed.getNextValue();
            const float mid = 0.5f * (L[i] + R[i]);
            const float side = 0.5f * (L[i] - R[i]) * w;
            L[i] = mid + side;
            R[i] = mid - side;
        }
    }

    // ---- Boost + limiter -------------------------------------------------
    driveSmoothed.setTargetValue (juce::Decibels::decibelsToGain (p.boost));
    outSmoothed.setTargetValue (juce::Decibels::decibelsToGain (p.outGain));

    const float ceiling = juce::Decibels::decibelsToGain (-0.3f);
    const float att = 1.0f - std::exp (-1.0f / (0.0003f * (float) sr));
    const float rel = 1.0f - std::exp (-1.0f / (0.08f * (float) sr));
    auto* dl = lookahead.getWritePointer (0);
    auto* dr = lookahead.getWritePointer (1);
    float minGain = 1.0f;

    for (int i = 0; i < n; ++i)
    {
        const float drive = driveSmoothed.getNextValue();
        const float inL = L[i] * drive, inR = R[i] * drive;

        float outL = inL, outR = inR;
        if (p.limOn)
        {
            const float peak = juce::jmax (std::abs (inL), std::abs (inR));
            const float target = peak > ceiling ? ceiling / peak : 1.0f;
            limGain += (target - limGain) * (target < limGain ? att : rel);
            minGain = juce::jmin (minGain, limGain);

            // delayed signal x smoothed gain, then hard ceiling as a backstop
            outL = juce::jlimit (-ceiling, ceiling, dl[lookPos] * limGain);
            outR = juce::jlimit (-ceiling, ceiling, dr[lookPos] * limGain);
            dl[lookPos] = inL;
            dr[lookPos] = inR;
            if (++lookPos >= lookaheadLen) lookPos = 0;
        }

        const float og = outSmoothed.getNextValue();
        L[i] = juce::jlimit (-2.0f, 2.0f, outL * og);
        R[i] = juce::jlimit (-2.0f, 2.0f, outR * og);
    }

    limiterReductionDb = p.limOn ? -juce::Decibels::gainToDecibels (minGain, -60.0f) : 0.0f;
}

} // namespace a2d
