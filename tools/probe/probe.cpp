// Console probe for the per-app capture engine.
// Starts a helper process that plays a looping WAV, captures it through
// process loopback, then mutes it in the Windows mixer to check whether the
// loopback tap is pre- or post-session-mute.
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>

#include "../../src/capture/AudioSessions.h"
#include "../../src/capture/ProcessLoopbackCapture.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace a2d;

static double measureRms (ProcessLoopbackCapture& cap, int ms)
{
    auto& ring = cap.getRing();
    ring.skip (ring.availableToRead());
    Sleep (ms);
    const size_t n = ring.availableToRead();
    double sum = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        float l, r;
        ring.peek (i, l, r);
        sum += (double) l * l + (double) r * r;
    }
    ring.advance (n);
    std::printf ("    frames=%zu  ", n);
    return n > 0 ? std::sqrt (sum / (2.0 * (double) n)) : 0.0;
}

int wmain (int argc, wchar_t** argv)
{
    std::wstring wav = argc > 1 ? argv[1] : L"C:\\Windows\\Media\\Ring06.wav";
    std::wstring cmd = L"powershell.exe -NoProfile -Command \"$p=New-Object Media.SoundPlayer '" + wav
                     + L"'; $p.PlayLooping(); Start-Sleep 25\"";

    STARTUPINFOW si { sizeof (si) };
    PROCESS_INFORMATION pi {};
    if (! CreateProcessW (nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
    {
        std::printf ("could not start player\n");
        return 1;
    }
    std::printf ("player pid=%lu, waiting for audio session...\n", pi.dwProcessId);
    Sleep (3000);

    auto apps = AudioSessions::listApps();
    std::printf ("audio apps:\n");
    for (auto& a : apps)
        std::wprintf (L"  pid=%u %s [%s]%s\n", a.rootPid, a.exeName.c_str(), a.displayName.c_str(), a.isActive ? L" ACTIVE" : L"");

    ProcessLoopbackCapture cap;
    cap.start (pi.dwProcessId, ProcessLoopbackCapture::Mode::includeProcessTree, 48000);
    for (int i = 0; i < 100 && cap.getState() == ProcessLoopbackCapture::State::starting; ++i) Sleep (20);
    if (cap.getState() != ProcessLoopbackCapture::State::running)
    {
        std::printf ("capture failed: %s\n", cap.getLastError().c_str());
        TerminateProcess (pi.hProcess, 0);
        return 2;
    }

    std::printf ("[1] include tree, unmuted:\n");
    std::printf ("rms=%.5f\n", measureRms (cap, 1500));

    std::printf ("[2] muted in mixer (%d sessions):\n", AudioSessions::setTreeMute (pi.dwProcessId, true));
    Sleep (300);
    std::printf ("rms=%.5f\n", measureRms (cap, 1500));

    std::printf ("[3] unmuted again (%d sessions):\n", AudioSessions::setTreeMute (pi.dwProcessId, false));
    Sleep (300);
    std::printf ("rms=%.5f\n", measureRms (cap, 1500));

    for (float v : { 0.1f, 0.01f, 0.001f, 0.0001f, 0.00001f })
    {
        AudioSessions::setTreeVolume (pi.dwProcessId, v);
        Sleep (300);
        const double rms = measureRms (cap, 1000);
        std::printf ("vol=%g readback=%g rms=%.8f compensated=%.5f\n", v, AudioSessions::getTreeVolume (pi.dwProcessId), rms, rms / v);
    }
    AudioSessions::setTreeVolume (pi.dwProcessId, 1.0f);

    cap.stop();
    std::printf ("[4] exclude own tree (system mix):\n");
    cap.start (GetCurrentProcessId(), ProcessLoopbackCapture::Mode::excludeProcessTree, 44100);
    Sleep (300);
    std::printf ("state=%d rms=%.5f\n", (int) cap.getState(), measureRms (cap, 1500));
    cap.stop();

    TerminateProcess (pi.hProcess, 0);
    CloseHandle (pi.hProcess);
    CloseHandle (pi.hThread);
    std::printf ("done\n");
    return 0;
}
