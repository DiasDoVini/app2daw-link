// Tiny helper for the safety test: loops a WAV file through the default
// output with PlaySound, so it owns its own Windows audio session under a
// unique executable name (a2d_tone.exe) that no other program uses.
//   a2d_tone <file.wav> <seconds>
#include <windows.h>
#include <mmsystem.h>
#include <cwchar>

#pragma comment(lib, "winmm.lib")

int wmain (int argc, wchar_t** argv)
{
    if (argc < 2)
        return 1;

    const int seconds = argc > 2 ? _wtoi (argv[2]) : 30;
    if (! PlaySoundW (argv[1], nullptr, SND_FILENAME | SND_ASYNC | SND_LOOP | SND_NODEFAULT))
        return 2;

    Sleep ((DWORD) seconds * 1000);
    PlaySoundW (nullptr, nullptr, 0);
    return 0;
}
