#pragma once

#include "ProcessLoopbackCapture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace a2d
{

// Audio-thread side of the capture: pulls frames from the ring at the host's
// clock. The capture runs on the Windows engine's clock, so the two drift
// apart slowly; a tiny adaptive resampling ratio (<= +/-0.2 %, inaudible)
// keeps the buffer at the target latency. Also guards against level spikes
// when the "silence original" gain compensation and the actual session volume
// are momentarily out of step.
class CaptureReader
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        reset();
    }

    void reset()
    {
        primed = false;
        frac = 1.0;
        ratio = 1.0;
        fadeIn = 0.0f;
    }

    void setTargetLatencyMs (float ms) { targetFrames = std::max (64.0, (double) ms * 0.001 * sr); }

    // Renders n frames into L/R (overwrites). gain is applied (compensation).
    void read (ProcessLoopbackCapture& cap, uint32_t flushRequest, float gain, float* L, float* R, int n)
    {
        auto& ring = cap.getRing();

        const uint32_t gen = cap.getGeneration();
        if (gen != lastGeneration || flushRequest != lastFlush)
        {
            lastGeneration = gen;
            lastFlush = flushRequest;
            ring.skip (ring.availableToRead());
            reset();
        }

        std::fill (L, L + n, 0.0f);
        std::fill (R, R + n, 0.0f);

        size_t avail = ring.availableToRead();

        if (! primed)
        {
            if ((double) avail < targetFrames + n)
            {
                fillMs.store (0.0f, std::memory_order_relaxed);
                return;
            }
            primed = true;
            fillEma = (double) avail;
            fadeIn = 0.0f;
        }

        // Way too much buffered (e.g. host was stalled): jump back to target.
        const double maxFill = targetFrames * 2.0 + n + 0.05 * sr;
        if ((double) avail > maxFill)
        {
            ring.skip (avail - (size_t) targetFrames);
            avail = ring.availableToRead();
            fillEma = (double) avail;
            resyncs.fetch_add (1, std::memory_order_relaxed);
        }

        // Spike guard: when compensating our own ducking, nothing legit can be
        // louder than ~+12 dBFS. Scan everything buffered BEFORE playing it.
        if (gain > 1.5f)
        {
            const float limit = 4.0f / gain;
            for (size_t i = 0; i < avail; ++i)
            {
                float l, r;
                ring.peek (i, l, r);
                if (std::abs (l) > limit || std::abs (r) > limit)
                {
                    ring.skip (avail);
                    reset();
                    guardTrips.fetch_add (1, std::memory_order_relaxed);
                    return;
                }
            }
        }

        // Drift control: proportional on the smoothed fill level.
        fillEma += 0.02 * ((double) avail - fillEma);
        const double errSeconds = (fillEma - targetFrames) / sr;
        const double targetRatio = 1.0 + std::clamp (errSeconds * 0.05, -0.002, 0.002);
        ratio += 0.05 * (targetRatio - ratio);

        const double endPos = frac + (n - 1) * ratio;
        const size_t needed = (size_t) std::floor (endPos) + 3;
        if (needed > avail)
        {
            underruns.fetch_add (1, std::memory_order_relaxed);
            reset();
            return;
        }

        for (int i = 0; i < n; ++i)
        {
            const double pos = frac + i * ratio;
            const size_t idx = (size_t) pos;
            const float t = (float) (pos - (double) idx);

            float l0, r0, l1, r1, l2, r2, l3, r3;
            ring.peek (idx - 1, l0, r0);
            ring.peek (idx,     l1, r1);
            ring.peek (idx + 1, l2, r2);
            ring.peek (idx + 2, l3, r3);

            float g = gain;
            if (fadeIn < 1.0f)
            {
                g *= fadeIn;
                fadeIn = std::min (1.0f, fadeIn + 1.0f / 512.0f);
            }

            L[i] = hermite (t, l0, l1, l2, l3) * g;
            R[i] = hermite (t, r0, r1, r2, r3) * g;
        }

        const double p = frac + n * ratio;
        const size_t consumed = (size_t) std::floor (p) - 1;
        ring.advance (consumed);
        frac = p - (double) consumed;

        fillMs.store ((float) (fillEma * 1000.0 / sr), std::memory_order_relaxed);
        ratioPpm.store ((float) ((ratio - 1.0) * 1.0e6), std::memory_order_relaxed);
    }

    // Stats for the UI.
    std::atomic<float> fillMs { 0.0f }, ratioPpm { 0.0f };
    std::atomic<uint32_t> underruns { 0 }, resyncs { 0 }, guardTrips { 0 };

private:
    static inline float hermite (float t, float y0, float y1, float y2, float y3) noexcept
    {
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + y1;
    }

    double sr = 48000.0, targetFrames = 1920.0;
    double frac = 1.0, ratio = 1.0, fillEma = 0.0;
    float fadeIn = 0.0f;
    bool primed = false;
    uint32_t lastGeneration = 0, lastFlush = 0;
};

} // namespace a2d
