#pragma once

#include <atomic>
#include <cstddef>
#include <cstring>
#include <vector>

namespace a2d
{

// Single-producer / single-consumer ring of interleaved stereo float frames.
// Producer: capture thread. Consumer: audio callback. Lock-free, wait-free.
class SpscAudioRing
{
public:
    void allocate (size_t capacityFrames)
    {
        // power of two for cheap masking
        size_t cap = 1;
        while (cap < capacityFrames) cap <<= 1;
        buffer.assign (cap * 2, 0.0f);
        mask = cap - 1;
        capacity = cap;
        writePos.store (0);
        readPos.store (0);
    }

    size_t capacityFrames() const noexcept { return capacity; }

    size_t availableToRead() const noexcept
    {
        return writePos.load (std::memory_order_acquire) - readPos.load (std::memory_order_relaxed);
    }

    size_t availableToWrite() const noexcept
    {
        return capacity - (writePos.load (std::memory_order_relaxed) - readPos.load (std::memory_order_acquire));
    }

    // Writes interleaved stereo frames (nullptr => silence). Unread frames are
    // never overwritten: input that does not fit is discarded and counted.
    size_t write (const float* interleaved, size_t frames) noexcept
    {
        const size_t space = availableToWrite();
        const size_t n = frames < space ? frames : space;
        size_t w = writePos.load (std::memory_order_relaxed);

        for (size_t i = 0; i < n; ++i)
        {
            const size_t idx = ((w + i) & mask) * 2;
            if (interleaved != nullptr)
            {
                buffer[idx]     = interleaved[i * 2];
                buffer[idx + 1] = interleaved[i * 2 + 1];
            }
            else
            {
                buffer[idx] = buffer[idx + 1] = 0.0f;
            }
        }

        writePos.store (w + n, std::memory_order_release);
        if (n < frames) overflowFrames.fetch_add (frames - n, std::memory_order_relaxed);
        return n;
    }

    // Peek a frame at offset from the read head (offset < availableToRead()).
    inline void peek (size_t offset, float& l, float& r) const noexcept
    {
        const size_t idx = ((readPos.load (std::memory_order_relaxed) + offset) & mask) * 2;
        l = buffer[idx];
        r = buffer[idx + 1];
    }

    void advance (size_t frames) noexcept
    {
        readPos.store (readPos.load (std::memory_order_relaxed) + frames, std::memory_order_release);
    }

    // Consumer-side discard (used to re-center latency).
    void skip (size_t frames) noexcept
    {
        const size_t avail = availableToRead();
        advance (frames < avail ? frames : avail);
    }

    size_t takeOverflowCount() noexcept { return overflowFrames.exchange (0); }

private:
    std::vector<float> buffer;
    size_t mask = 0, capacity = 0;
    std::atomic<size_t> writePos { 0 }, readPos { 0 };
    std::atomic<size_t> overflowFrames { 0 };
};

} // namespace a2d
