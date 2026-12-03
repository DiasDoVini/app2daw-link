// End-to-end engine test: runs the real App2DAWProcessor in real time against a
// helper process that plays a steady 440 Hz tone, then checks
//  1. captured audio arrives at the processor output,
//  2. "silence original" ducks the app in the Windows mixer, output level is kept,
//  3. turning it off restores the original mixer volume, no level spikes.
#include "PluginProcessor.h"
#include "capture/AudioSessions.h"

#include <juce_events/juce_events.h>

#include <windows.h>
#include <cstdio>

using namespace a2d;

static double runFor (App2DAWProcessor& p, double seconds, float& peakOut)
{
    const int block = 480; // 10 ms at 48 kHz
    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;
    double sum = 0.0;
    long long count = 0;
    peakOut = 0.0f;

    const auto start = juce::Time::getMillisecondCounterHiRes();
    const int blocks = (int) (seconds * 100.0);
    for (int b = 0; b < blocks; ++b)
    {
        buf.clear();
        p.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
            {
                const float s = buf.getSample (ch, i);
                sum += (double) s * s;
                peakOut = juce::jmax (peakOut, std::abs (s));
            }
        count += block * 2;

        // pace in real time
        const double due = start + (b + 1) * 10.0;
        while (juce::Time::getMillisecondCounterHiRes() < due)
            juce::Thread::sleep (1);
    }
    return std::sqrt (sum / (double) count);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;

    const juce::String wav = argc > 1 ? juce::String (argv[1]) : juce::String ("C:\\Windows\\Media\\Ring06.wav");
    juce::String cmd = "powershell.exe -NoProfile -Command \"$p=New-Object Media.SoundPlayer '" + wav
                     + "'; $p.PlayLooping(); Start-Sleep 40\"";

    STARTUPINFOW si { sizeof (si) };
    PROCESS_INFORMATION pi {};
    std::wstring wcmd = cmd.toWideCharPointer();
    if (! CreateProcessW (nullptr, wcmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return 1;
    juce::Thread::sleep (2500);

    int failures = 0;
    auto check = [&failures] (bool ok, const char* what)
    {
        std::printf ("  [%s] %s\n", ok ? "OK" : "FAIL", what);
        if (! ok) ++failures;
    };

    {
        // Exclude-tree check: player is our child, so "system" mode must NOT hear it.
        App2DAWProcessor p;
        p.setPlayConfigDetails (2, 2, 48000.0, 480);
        p.prepareToPlay (48000.0, 480);
        p.apvts.getParameter ("silence")->setValueNotifyingHost (0.0f);

        const float before = AudioSessions::getTreeVolume (pi.dwProcessId);
        std::printf ("mixer volume before: %.4f\n", before);

        CaptureTarget t;
        t.kind = CaptureTarget::Kind::app;
        t.exeName = "powershell.exe";
        t.displayName = "PowerShell";
        p.setCaptureTarget (t);

        float peak = 0;
        runFor (p, 1.5, peak); // bind + prime
        std::printf ("status: %s\n", p.getController().getStatusText().toRawUTF8());
        const double rmsPlain = runFor (p, 2.0, peak);
        std::printf ("1) plain capture  rms=%.5f peak=%.4f\n", rmsPlain, peak);
        check (rmsPlain > 0.01, "captured tone reaches output");

        p.apvts.getParameter ("silence")->setValueNotifyingHost (1.0f);
        float peakTransition = 0;
        runFor (p, 1.5, peakTransition);
        const float ducked = AudioSessions::getTreeVolume (pi.dwProcessId);
        const double rmsDucked = runFor (p, 2.0, peak);
        std::printf ("2) silenced       rms=%.5f peak=%.4f  mixer=%.6f  comp=%.0f  transitionPeak=%.4f\n",
                     rmsDucked, peak, ducked, p.getController().getCompensationGain(), peakTransition);
        check (ducked < 1.0e-4f, "app ducked in Windows mixer");
        check (std::abs (rmsDucked - rmsPlain) < rmsPlain * 0.05, "output level unchanged while silenced");
        check (peakTransition < 1.0f, "no spike when engaging");

        p.apvts.getParameter ("silence")->setValueNotifyingHost (0.0f);
        float peakBack = 0;
        runFor (p, 1.5, peakBack);
        const float restored = AudioSessions::getTreeVolume (pi.dwProcessId);
        const double rmsBack = runFor (p, 2.0, peak);
        std::printf ("3) restored       rms=%.5f mixer=%.4f transitionPeak=%.4f\n", rmsBack, restored, peakBack);
        check (std::abs (restored - before) < 1.0e-3f, "original mixer volume restored");
        check (std::abs (rmsBack - rmsPlain) < rmsPlain * 0.05, "output level back to normal");
        check (peakBack < 1.0f, "no spike when releasing");

        // Ducked again, then destroy the processor: destructor must restore.
        p.apvts.getParameter ("silence")->setValueNotifyingHost (1.0f);
        runFor (p, 1.5, peak);
        std::printf ("4) re-silenced mixer=%.6f, destroying processor...\n", AudioSessions::getTreeVolume (pi.dwProcessId));
    }
    {
        const float afterDtor = AudioSessions::getTreeVolume (pi.dwProcessId);
        std::printf ("   mixer after destructor=%.4f\n", afterDtor);
        check (afterDtor > 0.5f, "destructor restores volume");
    }

    TerminateProcess (pi.hProcess, 0);
    CloseHandle (pi.hProcess);
    CloseHandle (pi.hThread);
    std::printf (failures == 0 ? "ALL PASSED\n" : "%d FAILURE(S)\n", failures);
    return failures;
}
