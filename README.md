**English** | [Português (Brasil)](README.pt-BR.md)

# App2DAW Link

Captures the audio of **any Windows application** (browser, player, game, Spotify…) and puts it on a track in your DAW, or processes it directly in standalone mode, with EQ, compressor, ambience, stereo width and boost/limiter in real time.

- **No virtual driver.** It uses the *application loopback* API of Windows 10 (2004+) and Windows 11, which captures a process and its child processes (for example, all Chrome tabs).
- **VST3** (tested with Ableton Live 12) and **Standalone** (outputs to any sound card via WASAPI/DirectSound, and via ASIO if you build with the SDK).

## How it works

```
App (chrome.exe) ──render──► Windows audio engine ──► speakers (lowered to −100 dB)
                                   │
                    process loopback (per PID)
                                   ▼
                    lock-free ring buffer ──► adaptive resampler (drift ±0.2%)
                                   ▼
             ×compensation ► gain ► 5-band EQ ► compressor ► ambience ► width ► boost/limiter
                                   ▼
                     Ableton track  /  sound card (standalone)
```

**Mute original.** Windows loopback is captured *after* the app's volume in the mixer, so muting the app also mutes the capture. The plugin lowers the app to −100 dB in the mixer (inaudible) and multiplies the capture by 100000. Since everything is 32-bit float, the signal comes back identical (tested: 0.07439 → 0.07439). The original volume is restored:
- when you turn the option off or switch source;
- when the plugin is removed or the DAW closes;
- if the DAW crashes or is killed: a small watchdog process (`rundll32` with the plugin itself, or the `.exe` itself in standalone) waits for the host to end and restores the volumes listed in the recovery file (`%APPDATA%\App2DAW Link\ducked\`). This matters because Windows remembers each app's volume: without the restoration, the app would stay muted even after being reopened;
- if even the watchdog is killed, the next time the plugin opens.

There is also **peak protection**: before playing, the plugin scans the buffer and discards any audio that would exceed +12 dBFS after compensation. This covers, for example, an app that opens a new audio session before being lowered. Last comes a limiter with a −0.3 dBFS ceiling, on by default.

**Clock drift.** The app plays on the Windows clock and the DAW runs on the sound card's clock. A Hermite resampler with proportional control keeps the buffer on target (*Buffer* knob, default 40 ms), with no clicks and no perceptible pitch change.

## Build

Requirements: Visual Studio 2022 (Build Tools with C++), Windows SDK 10.0.20348 or newer, CMake ≥ 3.22 and git. CMake uses the JUCE in `external/JUCE` if the folder exists. If it doesn't, it downloads JUCE 8.0.9 by itself at configure time (FetchContent). To keep a local copy, first run `git clone --depth 1 --branch 8.0.9 https://github.com/juce-framework/JUCE.git external/JUCE`.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

What the build produces:
- `build\App2DAWLink_artefacts\Release\VST3\App2DAW Link.vst3`
- `build\App2DAWLink_artefacts\Release\Standalone\App2DAW Link.exe`

**ASIO (optional, standalone only):** download Steinberg's ASIO SDK and configure with `-DA2D_ASIO_SDK_DIR=C:\path\to\asiosdk`.

### Install the VST3 (PowerShell as administrator)

```powershell
Copy-Item -Recurse -Force "build\App2DAWLink_artefacts\Release\VST3\App2DAW Link.vst3" "C:\Program Files\Common Files\VST3\"
```

Then, in Ableton: *Preferences → Plug-ins → Use VST3 System Folder* turned on → *Rescan*.

## Using it in Ableton

1. Create an **audio track** and put *App2DAW Link* on it.
2. In **Source**, choose the app (the ones currently playing appear with ●). You can also choose *Whole system*, which captures everything except Ableton itself, so there is no feedback.
3. Keep **Mute original** on to hear only the processed version.
4. To record, route this track's output to another audio track (*Audio From → [plugin track] → Post FX*) and record on it.
5. **Mix track input** adds what already arrives on the track, such as a microphone or guitar, to the app's audio. It is useful for playing along with backing tracks.

The source is saved in the project by executable name. If the app is closed and opened again, the plugin reconnects by itself.

## Language

The interface is in **English** by default. Pick **Português (Brasil)** in the language box at the top right of the plugin window; the choice is saved with the project/plugin state. The language setting is shared by all plugin instances in the same host process.

## Using standalone

Open `App2DAW Link.exe` and, under *Options → Audio/MIDI Settings*, choose the output sound card. Select the app in **Source**. The standalone's audio input is off the mix by default (*Mix track input*).

## Test tools

| Target | What it does |
|---|---|
| `a2d_probe` | Tests per-process capture without JUCE, including mute and mixer volume |
| `a2d_engine_test <file.wav>` | Runs the real processor in real time against a process playing the WAV. Checks capture, mute/restore and absence of peaks |
| `a2d_safety_test` | Volume safety: two instances, fast on/off, source switching, restarted app, host killed (watchdog), plugin watchdog via `rundll32` and recovery without a watchdog |
| `a2d_ui_snapshot <output.png>` | Renders the interface to PNG |

Manual tests still to be automated: switching the default output device with *Mute original* on, and suspending/resuming the PC.

## License

The project's license has not been defined yet. Since JUCE is used under AGPLv3 and the VST3 SDK under GPLv3, distribution requires a GPLv3-compatible license and open source code (AGPLv3 is recommended). Third-party components are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Known limitations

- Windows 10 2004+ and Windows 11 only (the API doesn't exist in older versions).
- Games with anti-cheat that protect the process may block capture. In that case, use *Whole system*.
- While *Mute original* is on, the Windows mixer shows the app at 0. This is expected.
- Total latency is the buffer (default 40 ms) plus the DAW or sound card buffer. To play along, use 15–25 ms if the system can handle it.
