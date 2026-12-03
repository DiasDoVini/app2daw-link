#pragma once

#include <cstdint>

namespace a2d
{

// "Silence original" lowers apps to -100 dB in the Windows mixer, and Windows
// remembers that volume. If the host (DAW or standalone) is killed or crashes,
// nothing in it can restore the volume, so the app would stay silent until the
// plugin is opened again.
//
// The watchdog is a tiny helper process started the first time this process
// ducks something. It waits for the host process to exit and then restores
// every session listed in the host's recovery file
// (%APPDATA%\App2DAW Link\ducked\<pid>.txt). After a clean exit that file is
// already gone or only lists sessions that are not open, so it does nothing.
//
//  * plugin (DLL):  rundll32.exe "<plugin dll>",A2DVolumeWatchdog <host pid>
//  * standalone:    "<exe>" --a2d-volume-watchdog <host pid>
//
// The helper uses no JUCE and only restores sessions that are still at the
// duck level and are not claimed by another live App2DAW process.
namespace VolumeWatchdog
{
    // Starts the helper for the current process (once per process; thread safe).
    void ensureRunning();

    // Restores what the recovery file of hostPid lists, after hostPid exited.
    // Returns the number of sessions restored. Used by the helper and by tests.
    int restoreFor (uint32_t hostPid);

    // Waits for hostPid to exit, then restoreFor(hostPid).
    void watch (uint32_t hostPid);
}

} // namespace a2d
