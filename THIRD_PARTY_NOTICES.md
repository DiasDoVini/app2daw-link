# Third-party notices

App2DAW Link is built with the components below. The binaries (VST3 and Standalone, Windows x64) include code from each of them. The full license texts ship with the sources in `external/JUCE` (see the paths in the table).

| Component | Version | License | Where the text is |
|---|---|---|---|
| JUCE framework | 8.0.9 | AGPLv3, or the commercial JUCE 8 licence | `external/JUCE/LICENSE.md` |
| Steinberg VST3 SDK (bundled with JUCE) | as shipped in JUCE 8.0.9 | GPLv3, or the proprietary Steinberg VST3 License; `base/` and `public.sdk/` are BSD-3-Clause | `external/JUCE/modules/juce_audio_processors/format_types/VST3_SDK/*/LICENSE.txt` |
| zlib (in `juce_core`) | as shipped in JUCE | zlib license | `external/JUCE/modules/juce_core/zip/zlib/LICENSE` |
| libpng (in `juce_graphics`) | as shipped in JUCE | PNG Reference Library License v2 | `external/JUCE/modules/juce_graphics/image_formats/pnglib/LICENSE` |
| libjpeg (in `juce_graphics`) | as shipped in JUCE | Independent JPEG Group license | headers in `external/JUCE/modules/juce_graphics/image_formats/jpglib/` |
| SheenBidi (in `juce_graphics`) | as shipped in JUCE | Apache License 2.0 | `external/JUCE/modules/juce_graphics/unicode/sheenbidi/LICENSE` |
| FLAC and Ogg Vorbis (in `juce_audio_formats`) | as shipped in JUCE | BSD-style (Xiph.Org) | headers in `external/JUCE/modules/juce_audio_formats/codecs/` |
| Freeverb (basis of `juce::Reverb`) | | public domain | `external/JUCE/modules/juce_audio_basics/utilities/juce_Reverb.h` |

Because JUCE is used under the AGPLv3 and the VST3 SDK under the GPLv3, App2DAW Link must be distributed under a GPLv3-compatible license with its source code available (AGPLv3 is the natural choice).

**Not included in the official builds:**
- **ASIO SDK (Steinberg).** It is optional and only used if you build the standalone with `-DA2D_ASIO_SDK_DIR`. Check the ASIO SDK license terms before distributing a build that includes it.
- **Windows SDK / system libraries** (`ole32`, `mmdevapi`, `version`, `winmm`, `shell32`, `dwmapi`). These are part of Windows and are linked, not redistributed.

"VST" is a registered trademark of Steinberg Media Technologies GmbH. "Ableton" and "Ableton Link" are trademarks of Ableton AG. App2DAW Link is not affiliated with either company.
