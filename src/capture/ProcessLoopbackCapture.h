#pragma once

#include "SpscAudioRing.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <mutex>
#include <thread>

namespace a2d
{

// Captures the audio rendered by one process (and its child processes), or by
// every process EXCEPT one process tree, using the Windows 10 2004+/11
// "application loopback" API (AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK).
// No virtual driver is needed. Output: stereo float at the requested rate,
// pushed into an SPSC ring that the audio callback drains.
class ProcessLoopbackCapture
{
public:
    enum class Mode { includeProcessTree, excludeProcessTree };

    enum class State { stopped, starting, running, failed };

    ProcessLoopbackCapture();
    ~ProcessLoopbackCapture();

    // Starts (or restarts) capture. Non-blocking: activation happens on the
    // capture thread. sampleRate is the rate the ring will be filled at
    // (Windows converts with AUTOCONVERTPCM).
    void start (uint32_t processId, Mode mode, uint32_t sampleRate);
    void stop();

    State getState() const noexcept { return state.load(); }
    std::string getLastError() const;
    uint32_t getProcessId() const noexcept { return pid; }
    Mode getMode() const noexcept { return mode; }
    uint32_t getSampleRate() const noexcept { return rate; }

    SpscAudioRing& getRing() noexcept { return ring; }

    // Bumped on every start(); the consumer re-syncs when it changes.
    uint32_t getGeneration() const noexcept { return generation.load (std::memory_order_acquire); }

    // Peak of the most recent captured packet (for meters), linear.
    float getCapturePeak() const noexcept { return capturePeak.load (std::memory_order_relaxed); }

private:
    void threadMain();
    void setError (const char* what, long hr);

    SpscAudioRing ring;
    std::thread worker;
    std::atomic<bool> shouldRun { false };
    std::atomic<State> state { State::stopped };
    std::atomic<float> capturePeak { 0.0f };
    std::atomic<uint32_t> generation { 0 };

    uint32_t pid = 0, rate = 48000;
    Mode mode = Mode::includeProcessTree;

    mutable std::mutex errLock;
    std::string lastError;
};

} // namespace a2d
