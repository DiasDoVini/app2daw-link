#pragma once

#include "ProcessLoopbackCapture.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <map>
#include <mutex>

namespace a2d
{

// What the user wants to capture. Persisted in the plugin state by exe name,
// so it survives app restarts (PIDs change, exe names don't).
struct CaptureTarget
{
    enum class Kind { none, app, systemExceptHost };

    Kind kind = Kind::none;
    juce::String exeName;      // for Kind::app, e.g. "chrome.exe"
    juce::String displayName;  // for the UI

    bool operator== (const CaptureTarget& o) const
    {
        return kind == o.kind && exeName.equalsIgnoreCase (o.exeName);
    }
    bool operator!= (const CaptureTarget& o) const { return ! (*this == o); }
};

// Owns the loopback capture and a background thread that:
//  * (re)binds the target app by exe name, also after it restarts,
//  * restarts capture when the host sample rate changes,
//  * "silences the original": lowers the captured sessions to -100 dB in the
//    Windows mixer so the dry sound isn't heard, while the audio thread
//    compensates the gain exactly (loopback is taken after the session volume),
//  * restores every volume it changed, including after a crash (recovery file).
class CaptureController : private juce::Thread
{
public:
    static constexpr float duckLevel = 1.0e-5f;   // -100 dB

    CaptureController();
    ~CaptureController() override;

    void setTarget (const CaptureTarget& t);
    CaptureTarget getTarget() const;

    void setSampleRate (double sr);
    // The controller thread polls this parameter (0/1) for "silence original".
    void bindSilenceParameter (std::atomic<float>* p) { silenceParam = p; }

    ProcessLoopbackCapture& getCapture() noexcept { return capture; }

    // Gain the audio thread applies to undo our own ducking (1 when not ducked).
    float getCompensationGain() const noexcept { return compensation.load (std::memory_order_acquire); }

    // Bumped whenever buffered audio must be discarded (gain domain changed).
    uint32_t getFlushRequest() const noexcept { return flushRequest.load (std::memory_order_acquire); }

    enum class Status { idle, waitingForApp, starting, capturing, error };
    Status getStatus() const noexcept { return status.load(); }
    juce::String getStatusText() const;

    // Restores every volume this process changed (also called from the destructor).
    void restoreAllVolumes();

private:
    void run() override;
    void tick();
    void updateVolumes (bool wantDuck, uint32_t targetPid, CaptureTarget::Kind kind);

    void loadRecovery();
    void publishCompensation (float newGain);

    ProcessLoopbackCapture capture;

    mutable std::mutex lock;
    CaptureTarget target;
    juce::String statusText;
    std::atomic<bool> targetChanged { true };

    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<bool> silenceOriginal { false };
    std::atomic<std::atomic<float>*> silenceParam { nullptr };
    std::atomic<float> compensation { 1.0f };
    std::atomic<Status> status { Status::idle };

    uint32_t boundPid = 0;
    uint32_t boundRate = 0;
    CaptureTarget boundTarget;

    // Sessions this instance ducked (sessionId -> original volume). The
    // process-wide registry in the .cpp reference-counts them across instances.
    std::map<std::wstring, float> ownedDucks;
    std::atomic<uint32_t> flushRequest { 0 };
};

} // namespace a2d
