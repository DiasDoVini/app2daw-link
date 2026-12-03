// Volume-safety test for "silence original" (ducking the app in the Windows
// mixer). Runs the real processor against a2d_tone.exe (a helper that loops a
// 440 Hz tone and owns its own audio session) and checks that the app's mixer
// volume always comes back and the output never spikes:
//   S1  two instances on the same source
//   S2  rapid on/off toggling of "silence original"
//   S3  switching the source to "none" and back
//   S4  the captured app restarts while ducked
//   S5  the host is killed (TerminateProcess): the watchdog restores
//   S6  the plugin-DLL watchdog path (rundll32 "<vst3>",A2DVolumeWatchdog)
//   S7  host AND watchdog killed: the next plugin instance restores
// Not covered (manual): changing the default output device, sleep/resume.
//
//   a2d_safety_test [path\to\App2DAW Link.vst3 binary]
#include "PluginProcessor.h"
#include "capture/AudioSessions.h"
#include "capture/VolumeWatchdog.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <memory>
#include <vector>

using namespace a2d;

namespace
{
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? "OK" : "FAIL", what);
    std::fflush (stdout);
    if (! ok) ++failures;
}

juce::File exeDir() { return juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory(); }

juce::File recoveryDir()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("App2DAW Link").getChildFile ("ducked");
}

juce::File makeToneWav()
{
    auto f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("a2d_safety_tone.wav");
    f.deleteFile();
    juce::AudioBuffer<float> buf (2, 48000 * 2);
    for (int i = 0; i < buf.getNumSamples(); ++i)
    {
        const float s = 0.25f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / 48000.0);
        buf.setSample (0, i, s);
        buf.setSample (1, i, s);
    }
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), 48000.0, 2, 16, {}, 0));
    w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
    return f;
}

struct Proc
{
    PROCESS_INFORMATION pi {};
    bool ok = false;
    uint32_t pid() const { return pi.dwProcessId; }

    bool start (const juce::String& cmdLine)
    {
        STARTUPINFOW si { sizeof (si) };
        std::wstring cmd = cmdLine.toWideCharPointer();
        ok = CreateProcessW (nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != 0;
        return ok;
    }
    void kill()
    {
        if (! ok) return;
        TerminateProcess (pi.hProcess, 1);
        WaitForSingleObject (pi.hProcess, 3000);
        CloseHandle (pi.hProcess);
        CloseHandle (pi.hThread);
        ok = false;
    }
};

juce::String toneWav;

bool startTone (Proc& tone)
{
    const auto exe = exeDir().getChildFile ("a2d_tone.exe");
    if (! tone.start ("\"" + exe.getFullPathName() + "\" \"" + toneWav + "\" 300"))
        return false;
    for (int i = 0; i < 60; ++i)
    {
        if (AudioSessions::getTreeVolume (tone.pid()) >= 0.0f) return true;
        Sleep (50);
    }
    return false;
}

float toneVolume (const Proc& tone) { return AudioSessions::getTreeVolume (tone.pid()); }

bool waitVolume (const Proc& tone, bool ducked, int timeoutMs)
{
    for (int t = 0; t < timeoutMs; t += 50)
    {
        const float v = toneVolume (tone);
        if (ducked ? (v >= 0.0f && v < 1.0e-4f) : v > 0.5f) return true;
        Sleep (50);
    }
    return false;
}

std::unique_ptr<App2DAWProcessor> makeProcessor (bool silence)
{
    auto p = std::make_unique<App2DAWProcessor>();
    p->setPlayConfigDetails (2, 2, 48000.0, 480);
    p->prepareToPlay (48000.0, 480);
    p->apvts.getParameter ("silence")->setValueNotifyingHost (silence ? 1.0f : 0.0f);
    p->apvts.getParameter ("limOn")->setValueNotifyingHost (0.0f); // see raw spikes, not the limiter
    CaptureTarget t;
    t.kind = CaptureTarget::Kind::app;
    t.exeName = "a2d_tone.exe";
    t.displayName = "a2d tone";
    p->setCaptureTarget (t);
    return p;
}

struct RunResult { std::vector<double> rms; float peak = 0.0f; };

// Runs the processors in real time (10 ms blocks), calling onBlock(blockIndex) before each block.
RunResult run (std::initializer_list<App2DAWProcessor*> procs, double seconds,
               const std::function<void (int)>& onBlock = {})
{
    const int block = 480;
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    std::vector<double> sums (procs.size(), 0.0);
    RunResult r;
    long long count = 0;

    const auto start = juce::Time::getMillisecondCounterHiRes();
    const int blocks = (int) (seconds * 100.0);
    for (int b = 0; b < blocks; ++b)
    {
        if (onBlock) onBlock (b);
        size_t k = 0;
        for (auto* p : procs)
        {
            buf.clear();
            p->processBlock (buf, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < block; ++i)
                {
                    const float s = buf.getSample (ch, i);
                    sums[k] += (double) s * s;
                    r.peak = juce::jmax (r.peak, std::abs (s));
                }
            ++k;
        }
        count += block * 2;
        const double due = start + (b + 1) * 10.0;
        while (juce::Time::getMillisecondCounterHiRes() < due)
            juce::Thread::sleep (1);
    }
    for (auto s : sums) r.rms.push_back (std::sqrt (s / (double) count));
    return r;
}

bool closeTo (double a, double b) { return std::abs (a - b) < b * 0.08; }

std::vector<uint32_t> childrenOf (uint32_t parent)
{
    std::vector<uint32_t> pids;
    HANDLE snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe { sizeof (pe) };
    for (BOOL ok = Process32FirstW (snap, &pe); ok; ok = Process32NextW (snap, &pe))
        if (pe.th32ParentProcessID == parent && _wcsicmp (pe.szExeFile, L"conhost.exe") != 0)
            pids.push_back (pe.th32ProcessID);
    CloseHandle (snap);
    return pids;
}

void killPid (uint32_t pid)
{
    if (HANDLE h = OpenProcess (PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid))
    {
        TerminateProcess (h, 1);
        WaitForSingleObject (h, 3000);
        CloseHandle (h);
    }
}

// Child modes ------------------------------------------------------------------
int childDuck()
{
    auto p = makeProcessor (true);
    run ({ p.get() }, 30.0);
    return 0;
}

int childIdle()
{
    // A fresh process: loads the recovery files of dead processes and restores.
    App2DAWProcessor p;
    p.setPlayConfigDetails (2, 2, 48000.0, 480);
    p.prepareToPlay (48000.0, 480);
    run ({ &p }, 2.0);
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    const juce::String arg1 = argc > 1 ? juce::String (argv[1]) : juce::String();
    if (arg1 == "--child-duck") return childDuck();
    if (arg1 == "--child-idle") return childIdle();

    toneWav = makeToneWav().getFullPathName();
    const juce::String selfExe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName();

    Proc tone;
    if (! startTone (tone))
    {
        std::printf ("could not start a2d_tone.exe\n");
        return 1;
    }
    const float before = toneVolume (tone);
    std::printf ("tone pid %u, mixer volume %.4f\n", tone.pid(), before);

    double rmsPlain = 0.0;
    {
        std::printf ("S0 baseline (silence off)\n");
        auto p = makeProcessor (false);
        run ({ p.get() }, 1.5);
        rmsPlain = run ({ p.get() }, 2.0).rms[0];
        std::printf ("  rms %.5f  status: %s\n", rmsPlain, p->getController().getStatusText().toRawUTF8());
        check (rmsPlain > 0.05, "tone captured");
    }

    {
        std::printf ("S1 two instances on the same source\n");
        auto p1 = makeProcessor (true);
        auto p2 = makeProcessor (true);
        run ({ p1.get(), p2.get() }, 2.0);
        auto r = run ({ p1.get(), p2.get() }, 2.0);
        std::printf ("  rms %.5f / %.5f  peak %.4f  mixer %.6f\n", r.rms[0], r.rms[1], r.peak, toneVolume (tone));
        check (waitVolume (tone, true, 1000), "ducked with both");
        check (closeTo (r.rms[0], rmsPlain) && closeTo (r.rms[1], rmsPlain), "both outputs at the normal level");
        p2.reset();
        auto r1 = run ({ p1.get() }, 1.5);
        std::printf ("  after removing #2: rms %.5f peak %.4f mixer %.6f\n", r1.rms[0], r1.peak, toneVolume (tone));
        check (toneVolume (tone) < 1.0e-4f, "still ducked while #1 remains");
        check (closeTo (r1.rms[0], rmsPlain) && r1.peak < 1.0f, "#1 unaffected");
        p1.reset();
        check (std::abs (toneVolume (tone) - before) < 1.0e-3f, "restored after removing #1");
    }

    {
        std::printf ("S2 rapid toggling\n");
        auto p = makeProcessor (false);
        run ({ p.get() }, 1.0);
        juce::Random rnd (1234);
        int nextToggle = 10;
        bool on = false;
        int toggles = 0;
        auto r = run ({ p.get() }, 8.0, [&] (int b)
        {
            if (b == nextToggle)
            {
                on = ! on;
                ++toggles;
                p->apvts.getParameter ("silence")->setValueNotifyingHost (on ? 1.0f : 0.0f);
                nextToggle = b + 5 + rnd.nextInt (35); // 50..400 ms
            }
        });
        p->apvts.getParameter ("silence")->setValueNotifyingHost (0.0f);
        run ({ p.get() }, 1.0);
        std::printf ("  %d toggles  peak %.4f  guard trips %u\n", toggles, r.peak, p->getReader().guardTrips.load());
        check (r.peak < 1.0f, "no spike while toggling");
        check (std::abs (toneVolume (tone) - before) < 1.0e-3f, "volume back to original after toggling");
    }

    {
        std::printf ("S3 source -> none -> source\n");
        auto p = makeProcessor (true);
        run ({ p.get() }, 2.0);
        check (toneVolume (tone) < 1.0e-4f, "ducked");
        p->setCaptureTarget ({});
        run ({ p.get() }, 1.0);
        check (std::abs (toneVolume (tone) - before) < 1.0e-3f, "restored when source is none");
        p->setCaptureTarget ({ CaptureTarget::Kind::app, "a2d_tone.exe", "a2d tone" });
        auto r = run ({ p.get() }, 2.5);
        check (toneVolume (tone) < 1.0e-4f, "ducked again");
        std::printf ("  peak %.4f\n", r.peak);
        check (r.peak < 1.0f, "no spike");
        p.reset();
        check (std::abs (toneVolume (tone) - before) < 1.0e-3f, "restored on destroy");
    }

    {
        std::printf ("S4 captured app restarts while ducked\n");
        auto p = makeProcessor (true);
        run ({ p.get() }, 2.0);
        check (toneVolume (tone) < 1.0e-4f, "ducked");
        tone.kill();
        run ({ p.get() }, 0.5);
        check (startTone (tone), "tone restarted");
        std::printf ("  new tone pid %u, initial mixer %.6f\n", tone.pid(), toneVolume (tone));
        run ({ p.get() }, 2.0);
        auto r = run ({ p.get() }, 2.0);
        std::printf ("  rms %.5f peak %.4f mixer %.6f status: %s\n", r.rms[0], r.peak, toneVolume (tone),
                     p->getController().getStatusText().toRawUTF8());
        check (toneVolume (tone) < 1.0e-4f, "new instance of the app ducked");
        check (closeTo (r.rms[0], rmsPlain) && r.peak < 1.0f, "output normal after rebind");
        p->apvts.getParameter ("silence")->setValueNotifyingHost (0.0f);
        run ({ p.get() }, 1.0);
        check (std::abs (toneVolume (tone) - before) < 1.0e-3f, "original volume restored");
    }

    {
        std::printf ("S5 host killed -> watchdog restores\n");
        Proc child;
        child.start ("\"" + selfExe + "\" --child-duck");
        const bool ducked = waitVolume (tone, true, 8000);
        check (ducked, "child host ducked the app");
        Sleep (500);
        const auto watchers = childrenOf (child.pid());
        std::printf ("  watchdog processes: %d\n", (int) watchers.size());
        check (watchers.size() == 1, "one watchdog started");
        child.kill();
        const bool restored = waitVolume (tone, false, 4000);
        std::printf ("  mixer after kill: %.4f\n", toneVolume (tone));
        check (restored && std::abs (toneVolume (tone) - before) < 1.0e-3f, "volume restored after host was killed");
        check (! recoveryDir().getChildFile (juce::String ((int) child.pid()) + ".txt").exists(), "recovery file cleaned up");
    }

    {
        std::printf ("S6 plugin DLL watchdog (rundll32)\n");
        juce::File dll = argc > 1 ? juce::File (arg1)
                                  : exeDir().getParentDirectory().getChildFile ("App2DAWLink_artefacts/Release/VST3/App2DAW Link.vst3/Contents/x86_64-win/App2DAW Link.vst3");
        if (! dll.existsAsFile())
        {
            std::printf ("  skipped: %s not found\n", dll.getFullPathName().toRawUTF8());
        }
        else
        {
            std::wstring sessionId;
            AudioSessions::visitSessions ([&] (const SessionInfo& s) -> std::optional<float>
            {
                if (s.pid == tone.pid() && sessionId.empty()) sessionId = s.sessionId;
                return std::nullopt;
            });
            Proc fakeHost;
            fakeHost.start ("cmd.exe /c ping -n 60 127.0.0.1 >nul");
            recoveryDir().createDirectory();
            const auto file = recoveryDir().getChildFile (juce::String ((int) fakeHost.pid()) + ".txt");
            file.replaceWithText (juce::String (sessionId.c_str()) + "\t" + juce::String (before, 6) + "\n");
            AudioSessions::setTreeVolume (tone.pid(), CaptureController::duckLevel);

            Proc watchdog;
            watchdog.start ("rundll32.exe \"" + dll.getFullPathName() + "\",A2DVolumeWatchdog " + juce::String ((int) fakeHost.pid()));
            Sleep (1500);
            check (WaitForSingleObject (watchdog.pi.hProcess, 0) == WAIT_TIMEOUT, "rundll32 watchdog waiting on the host");
            check (toneVolume (tone) < 1.0e-4f, "nothing restored while the host lives");
            fakeHost.kill();
            const bool restored = waitVolume (tone, false, 4000);
            check (restored && std::abs (toneVolume (tone) - before) < 1.0e-3f, "rundll32 watchdog restored the volume");
            check (WaitForSingleObject (watchdog.pi.hProcess, 3000) == WAIT_OBJECT_0, "rundll32 watchdog exited");
            check (! file.exists(), "recovery file cleaned up");
            watchdog.kill();
        }
    }

    {
        std::printf ("S7 host and watchdog killed -> next instance restores\n");
        Proc child;
        child.start ("\"" + selfExe + "\" --child-duck");
        check (waitVolume (tone, true, 8000), "child host ducked the app");
        Sleep (500);
        for (auto w : childrenOf (child.pid()))
            killPid (w);
        child.kill();
        Sleep (1000);
        std::printf ("  mixer with no watchdog: %.6f\n", toneVolume (tone));
        check (toneVolume (tone) < 1.0e-4f, "app left ducked (expected without watchdog)");
        Proc idle;
        idle.start ("\"" + selfExe + "\" --child-idle");
        WaitForSingleObject (idle.pi.hProcess, 10000);
        idle.kill();
        check (std::abs (toneVolume (tone) - before) < 1.0e-3f, "next plugin instance restored the volume");
    }

    tone.kill();
    std::printf (failures == 0 ? "ALL PASSED\n" : "%d FAILURE(S)\n", failures);
    return failures;
}
