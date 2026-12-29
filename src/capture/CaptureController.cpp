#include "CaptureController.h"
#include "AudioSessions.h"
#include "VolumeWatchdog.h"
#include "i18n/Tr.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

namespace a2d
{

namespace
{
    // Sessions ducked by any instance in this process: sessionId -> {original volume, users}.
    struct DuckEntry { float original = 1.0f; int users = 0; };

    std::mutex gLock;
    std::map<std::wstring, DuckEntry> gDucked;
    std::map<std::wstring, float> gPendingRestore; // left over from a crashed run

    juce::File recoveryDir()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("App2DAW Link").getChildFile ("ducked");
    }

    juce::File ownRecoveryFile()
    {
        return recoveryDir().getChildFile (juce::String ((int) GetCurrentProcessId()) + ".txt");
    }

    bool isDucked (float v) { return v <= CaptureController::duckLevel * 4.0f; }

    // Called with gLock held.
    void writeRecoveryLocked()
    {
        juce::String text;
        for (auto& [id, e] : gDucked)
            text << juce::String (id.c_str()) << "\t" << juce::String (e.original, 6) << "\n";
        for (auto& [id, v] : gPendingRestore)
            if (gDucked.find (id) == gDucked.end())
                text << juce::String (id.c_str()) << "\t" << juce::String (v, 6) << "\n";

        auto f = ownRecoveryFile();
        if (text.isEmpty())
            f.deleteFile();
        else
        {
            recoveryDir().createDirectory();
            f.replaceWithText (text);
        }
    }

    bool gRecoveryLoaded = false;
}

CaptureController::CaptureController() : juce::Thread ("App2DAW capture control")
{
    loadRecovery();
    startThread (juce::Thread::Priority::low);
}

CaptureController::~CaptureController()
{
    signalThreadShouldExit();
    notify();
    stopThread (3000);
    capture.stop();
    restoreAllVolumes();
}

void CaptureController::setTarget (const CaptureTarget& t)
{
    {
        std::lock_guard<std::mutex> l (lock);
        target = t;
    }
    targetChanged = true;
    notify();
}

CaptureTarget CaptureController::getTarget() const
{
    std::lock_guard<std::mutex> l (lock);
    return target;
}

void CaptureController::setSampleRate (double sr)
{
    if (sr > 0.0 && sr != sampleRate.load())
    {
        sampleRate = sr;
        notify();
    }
}

juce::String CaptureController::getStatusText() const
{
    std::lock_guard<std::mutex> l (lock);
    return statusText;
}

void CaptureController::run()
{
    CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    while (! threadShouldExit())
    {
        tick();
        wait (250);
    }
    CoUninitialize();
}

void CaptureController::tick()
{
    if (auto* p = silenceParam.load())
        silenceOriginal = p->load() > 0.5f;

    const CaptureTarget wanted = getTarget();
    const auto rate = (uint32_t) juce::roundToInt (sampleRate.load());
    const uint32_t hostPid = GetCurrentProcessId();

    auto setStatus = [this] (Status s, const juce::String& text)
    {
        status = s;
        std::lock_guard<std::mutex> l (lock);
        statusText = text;
    };

    // ---- decide which PID we should be capturing ---------------------------
    uint32_t pid = 0;
    if (wanted.kind == CaptureTarget::Kind::app)
    {
        pid = (boundTarget == wanted && AudioSessions::isProcessAlive (boundPid))
                ? boundPid
                : AudioSessions::findAppRootPid (wanted.exeName.toWideCharPointer());
    }
    else if (wanted.kind == CaptureTarget::Kind::systemExceptHost)
    {
        pid = hostPid;
    }

    const bool needRestart = targetChanged.exchange (false) || pid != boundPid || rate != boundRate
                             || wanted != boundTarget || capture.getState() == ProcessLoopbackCapture::State::failed;

    if (needRestart)
    {
        if (wanted.kind == CaptureTarget::Kind::none)
        {
            capture.stop();
            boundPid = 0;
            setStatus (Status::idle, i18n::tr ("No source selected"));
        }
        else if (pid == 0)
        {
            capture.stop();
            boundPid = 0;
            setStatus (Status::waitingForApp, i18n::tr ("Waiting for %s to open...").replace ("%s", wanted.displayName));
        }
        else if (! (pid == boundPid && rate == boundRate && wanted == boundTarget
                    && capture.getState() == ProcessLoopbackCapture::State::running))
        {
            const auto mode = wanted.kind == CaptureTarget::Kind::app ? ProcessLoopbackCapture::Mode::includeProcessTree
                                                                      : ProcessLoopbackCapture::Mode::excludeProcessTree;
            capture.start (pid, mode, rate);
            for (int i = 0; i < 100 && capture.getState() == ProcessLoopbackCapture::State::starting; ++i)
                juce::Thread::sleep (10);
            boundPid = pid;
        }
        boundRate = rate;
        boundTarget = wanted;
    }

    switch (capture.getState())
    {
        case ProcessLoopbackCapture::State::running:
            setStatus (Status::capturing, wanted.kind == CaptureTarget::Kind::app
                                              ? i18n::tr ("Capturing %s (PID %d)").replace ("%s", wanted.displayName).replace ("%d", juce::String ((int) boundPid))
                                              : i18n::tr ("Capturing the whole system (except this program)"));
            break;
        case ProcessLoopbackCapture::State::failed:
            setStatus (Status::error, i18n::tr ("Error: %s").replace ("%s", juce::String (capture.getLastError())));
            break;
        case ProcessLoopbackCapture::State::starting:
            setStatus (Status::starting, i18n::tr ("Starting capture..."));
            break;
        case ProcessLoopbackCapture::State::stopped:
            break;
    }

    const bool wantDuck = silenceOriginal.load() && wanted.kind != CaptureTarget::Kind::none
                          && capture.getState() == ProcessLoopbackCapture::State::running;

    // Going back to normal volume: drop the compensation BEFORE raising the
    // mixer volume, so nothing is ever amplified by 100 dB.
    if (! wantDuck && compensation.load() > 1.0f)
    {
        publishCompensation (1.0f);
        juce::Thread::sleep (60);
    }

    updateVolumes (wantDuck, boundPid, wanted.kind);
}

void CaptureController::updateVolumes (bool wantDuck, uint32_t targetPid, CaptureTarget::Kind kind)
{
    const uint32_t hostPid = GetCurrentProcessId();
    const uint32_t hostRoot = AudioSessions::resolveRootPid (hostPid);
    float activeTargetVolume = -1.0f;
    bool registryChanged = false;
    bool volumesJustChanged = false;

    // Before lowering anything, make sure a helper process will restore the
    // volumes if this host dies without running our destructor.
    if (wantDuck)
        VolumeWatchdog::ensureRunning();

    std::unique_lock<std::mutex> l (gLock);

    AudioSessions::visitSessions ([&] (const SessionInfo& s) -> std::optional<float>
    {
        if (s.sessionId.empty()) return std::nullopt;

        bool isTarget = false;
        if (kind == CaptureTarget::Kind::app)
            isTarget = ! s.isSystemSounds && s.rootPid == targetPid;
        else if (kind == CaptureTarget::Kind::systemExceptHost)
            isTarget = s.isSystemSounds || (s.rootPid != hostRoot && s.pid != hostPid);

        const bool owned = ownedDucks.find (s.sessionId) != ownedDucks.end();

        if (wantDuck && isTarget)
        {
            if (! owned)
            {
                auto& e = gDucked[s.sessionId];
                if (e.users == 0)
                {
                    // Original volume: current one, or what a crashed run left behind.
                    auto pending = gPendingRestore.find (s.sessionId);
                    e.original = ! isDucked (s.volume) ? s.volume
                               : pending != gPendingRestore.end() ? pending->second : 1.0f;
                }
                ++e.users;
                ownedDucks[s.sessionId] = e.original;
                registryChanged = true;
            }

            if (s.active || activeTargetVolume < 0.0f)
                activeTargetVolume = duckLevel;

            if (std::abs (s.volume - duckLevel) > duckLevel * 0.01f)
            {
                volumesJustChanged = true;
                return duckLevel;
            }
            return std::nullopt;
        }

        if (owned)
        {
            ownedDucks.erase (s.sessionId);
            auto it = gDucked.find (s.sessionId);
            registryChanged = true;
            if (it != gDucked.end() && --it->second.users <= 0)
            {
                const float original = it->second.original;
                gDucked.erase (it);
                gPendingRestore.erase (s.sessionId);
                return original;
            }
            return std::nullopt;
        }

        // Leftover from a crashed run: restore once we see it still ducked.
        if (auto p = gPendingRestore.find (s.sessionId); p != gPendingRestore.end() && gDucked.find (s.sessionId) == gDucked.end())
        {
            const float original = p->second;
            gPendingRestore.erase (p);
            registryChanged = true;
            if (isDucked (s.volume))
                return original;
        }

        if (isTarget && (s.active || activeTargetVolume < 0.0f))
            activeTargetVolume = s.volume;

        return std::nullopt;
    });

    // Sessions that vanished (app closed) while owned: drop our claim; the
    // volume stays persisted by Windows, so keep it pending for restore.
    if (! wantDuck && ! ownedDucks.empty())
    {
        for (auto& [id, original] : ownedDucks)
        {
            auto it = gDucked.find (id);
            if (it != gDucked.end() && --it->second.users <= 0)
            {
                gPendingRestore[id] = it->second.original;
                gDucked.erase (it);
            }
        }
        ownedDucks.clear();
        registryChanged = true;
    }

    if (registryChanged)
        writeRecoveryLocked();
    l.unlock();

    // Compensate only for our own ducking level, never for the user's mixer
    // setting. When ducking was just applied, give the Windows volume ramp time
    // to finish before switching (the audio thread also guards against peaks).
    const float wantedGain = (activeTargetVolume > 0.0f && isDucked (activeTargetVolume)) ? 1.0f / activeTargetVolume : 1.0f;
    if (wantedGain > compensation.load() && volumesJustChanged)
        juce::Thread::sleep (120);
    publishCompensation (wantedGain);
}

void CaptureController::restoreAllVolumes()
{
    publishCompensation (1.0f);
    std::lock_guard<std::mutex> l (gLock);
    if (ownedDucks.empty()) return;

    std::map<std::wstring, float> toRestore;
    for (auto& [id, original] : ownedDucks)
    {
        auto it = gDucked.find (id);
        if (it != gDucked.end() && --it->second.users <= 0)
        {
            toRestore[id] = it->second.original;
            gDucked.erase (it);
        }
    }
    ownedDucks.clear();

    if (! toRestore.empty())
    {
        AudioSessions::visitSessions ([&] (const SessionInfo& s) -> std::optional<float>
        {
            auto it = toRestore.find (s.sessionId);
            if (it == toRestore.end()) return std::nullopt;
            const float v = it->second;
            toRestore.erase (it);
            return v;
        });
        // Sessions not present right now are restored on the next run.
        for (auto& [id, v] : toRestore)
            gPendingRestore[id] = v;
    }

    writeRecoveryLocked();
}

void CaptureController::loadRecovery()
{
    std::lock_guard<std::mutex> l (gLock);
    if (gRecoveryLoaded) return;
    gRecoveryLoaded = true;

    // Files of processes that no longer run (crashed) are merged and deleted.
    for (auto& f : recoveryDir().findChildFiles (juce::File::findFiles, false, "*.txt"))
    {
        const auto pid = (uint32_t) f.getFileNameWithoutExtension().getIntValue();
        if (pid == GetCurrentProcessId() || ! AudioSessions::isProcessAlive (pid))
        {
            juce::StringArray lines;
            lines.addLines (f.loadFileAsString());
            for (auto& line : lines)
            {
                const auto id = line.upToFirstOccurrenceOf ("\t", false, false);
                const auto vol = line.fromFirstOccurrenceOf ("\t", false, false).getFloatValue();
                if (id.isNotEmpty() && vol > 0.0f)
                    gPendingRestore[id.toWideCharPointer()] = vol;
            }
            f.deleteFile();
        }
    }
    writeRecoveryLocked();
}

void CaptureController::publishCompensation (float newGain)
{
    newGain = juce::jlimit (1.0f, 1.0f / duckLevel, newGain);
    if (std::abs (newGain - compensation.load()) <= newGain * 1.0e-3f)
        return;

    // Audio already buffered was captured at the old gain: drop it, then switch.
    compensation.store (newGain, std::memory_order_release);
    flushRequest.fetch_add (1, std::memory_order_acq_rel);
}

} // namespace a2d
