#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace a2d
{

// An application that owns (or owned) at least one Windows audio session.
// Child processes (e.g. a browser's audio service process) are folded into
// their top-most ancestor with the same executable, so "chrome.exe" appears once.
struct AudioApp
{
    uint32_t rootPid = 0;
    std::wstring exeName;      // e.g. L"chrome.exe"
    std::wstring displayName;  // friendly name (file description) if available
    bool isActive = false;     // currently rendering audio
    bool hasSession = false;   // has (had) an audio session; false = just an open window
};

// One Windows audio session (one per app per output device, roughly).
struct SessionInfo
{
    uint32_t pid = 0;
    uint32_t rootPid = 0;
    std::wstring exeName;
    std::wstring sessionId;   // stable across runs (Windows stores volume per id)
    float volume = 1.0f;
    bool muted = false;
    bool active = false;
    bool isSystemSounds = false; // Windows notification sounds (pid may be 0)
};

namespace AudioSessions
{
    // Enumerates every non-system session on every active render device in one
    // pass. If decide() returns a value, the session's mixer volume is set to it.
    void visitSessions (const std::function<std::optional<float> (const SessionInfo&)>& decide);

    // True while the process exists.
    bool isProcessAlive (uint32_t pid);

    // Top-most process (same-exe ancestry) running exeName, preferring one with
    // an active audio session. 0 if not running.
    uint32_t findAppRootPid (const std::wstring& exeName);

    // Lists apps with audio sessions on any active render device, plus every
    // other app with a visible top-level window (browsers such as Chrome/Brave
    // only create their audio process while something plays, but capturing the
    // main process also catches child processes started later).
    // Must be called from a thread that may initialise COM (not the audio thread).
    std::vector<AudioApp> listApps();

    // Resolves a PID to the top-most ancestor running the same executable.
    uint32_t resolveRootPid (uint32_t pid);

    // Mutes / unmutes (Windows volume mixer) every session that belongs to the
    // process tree rooted at rootPid. Returns number of sessions touched.
    int setTreeMute (uint32_t rootPid, bool mute);

    // Sets the Windows mixer volume (0..1) of every session in the tree.
    int setTreeVolume (uint32_t rootPid, float volume);

    // Reads the mixer volume of the first session in the tree (-1 if none).
    float getTreeVolume (uint32_t rootPid);

    // Executable file name of a process ("" if not accessible).
    std::wstring exeNameOf (uint32_t pid);
}

} // namespace a2d
