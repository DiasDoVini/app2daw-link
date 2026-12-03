#include "VolumeWatchdog.h"
#include "AudioSessions.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>

#include <cstdlib>
#include <cwchar>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#pragma comment(lib, "shell32.lib")

namespace a2d
{

namespace
{
    // Must match CaptureController: duckLevel = 1e-5, "ducked" = <= 4 * duckLevel.
    constexpr float duckedThreshold = 4.0e-5f;
    constexpr const wchar_t* exeFlag = L"--a2d-volume-watchdog";

    std::wstring recoveryDir()
    {
        PWSTR appData = nullptr;
        std::wstring dir;
        if (SUCCEEDED (SHGetKnownFolderPath (FOLDERID_RoamingAppData, 0, nullptr, &appData)))
            dir = std::wstring (appData) + L"\\App2DAW Link\\ducked";
        CoTaskMemFree (appData);
        return dir;
    }

    std::wstring recoveryFileFor (uint32_t pid)
    {
        return recoveryDir() + L"\\" + std::to_wstring (pid) + L".txt";
    }

    // Format written by CaptureController: UTF-8 lines "sessionId<TAB>volume".
    std::map<std::wstring, float> readRecovery (const std::wstring& path)
    {
        std::map<std::wstring, float> result;
        HANDLE f = CreateFileW (path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE)
            return result;

        std::string bytes;
        char buf[4096];
        DWORD got = 0;
        while (ReadFile (f, buf, sizeof (buf), &got, nullptr) && got > 0)
            bytes.append (buf, got);
        CloseHandle (f);

        if (bytes.empty())
            return result;

        const int n = MultiByteToWideChar (CP_UTF8, 0, bytes.data(), (int) bytes.size(), nullptr, 0);
        std::wstring text ((size_t) n, L'\0');
        MultiByteToWideChar (CP_UTF8, 0, bytes.data(), (int) bytes.size(), text.data(), n);

        size_t pos = 0;
        while (pos < text.size())
        {
            size_t end = text.find (L'\n', pos);
            if (end == std::wstring::npos) end = text.size();
            std::wstring line = text.substr (pos, end - pos);
            pos = end + 1;

            if (! line.empty() && line.back() == L'\r')
                line.pop_back();
            const size_t tab = line.find (L'\t');
            if (tab == std::wstring::npos || tab == 0)
                continue;

            const float vol = std::wcstof (line.c_str() + tab + 1, nullptr);
            if (vol > 0.0f && vol <= 1.0f)
                result[line.substr (0, tab)] = vol;
        }
        return result;
    }

    void writeRecovery (const std::wstring& path, const std::map<std::wstring, float>& entries)
    {
        if (entries.empty())
        {
            DeleteFileW (path.c_str());
            return;
        }

        std::wstring text;
        for (auto& [id, v] : entries)
        {
            wchar_t num[32];
            swprintf (num, 32, L"%.6f", (double) v);
            text += id + L"\t" + num + L"\r\n";
        }

        const int n = WideCharToMultiByte (CP_UTF8, 0, text.data(), (int) text.size(), nullptr, 0, nullptr, nullptr);
        std::string bytes ((size_t) n, '\0');
        WideCharToMultiByte (CP_UTF8, 0, text.data(), (int) text.size(), bytes.data(), n, nullptr, nullptr);

        HANDLE f = CreateFileW (path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (f == INVALID_HANDLE_VALUE)
            return;
        DWORD written = 0;
        WriteFile (f, bytes.data(), (DWORD) bytes.size(), &written, nullptr);
        CloseHandle (f);
    }

    // Session ids that another running App2DAW process still holds ducked.
    std::set<std::wstring> idsClaimedByOthers (uint32_t exceptPid)
    {
        std::set<std::wstring> ids;
        WIN32_FIND_DATAW fd {};
        HANDLE h = FindFirstFileW ((recoveryDir() + L"\\*.txt").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            return ids;
        do
        {
            const auto pid = (uint32_t) std::wcstoul (fd.cFileName, nullptr, 10);
            if (pid == 0 || pid == exceptPid || ! AudioSessions::isProcessAlive (pid))
                continue;
            for (auto& [id, v] : readRecovery (recoveryDir() + L"\\" + fd.cFileName))
                ids.insert (id);
        } while (FindNextFileW (h, &fd));
        FindClose (h);
        return ids;
    }

    HMODULE thisModule()
    {
        HMODULE hm = nullptr;
        GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR> (&thisModule), &hm);
        return hm;
    }

    std::wstring modulePath (HMODULE hm)
    {
        std::wstring path (MAX_PATH, L'\0');
        for (;;)
        {
            const DWORD n = GetModuleFileNameW (hm, path.data(), (DWORD) path.size());
            if (n == 0) return {};
            if (n < path.size()) { path.resize (n); return path; }
            path.resize (path.size() * 2);
        }
    }

    // Standalone build: "<exe> --a2d-volume-watchdog <pid>" runs the watchdog
    // before JUCE starts any UI. Only honoured when this code lives in the exe
    // (never inside a DAW that loaded the plugin DLL).
    struct ExeEntryHook
    {
        ExeEntryHook()
        {
            if (thisModule() != GetModuleHandleW (nullptr))
                return;
            const wchar_t* cmd = GetCommandLineW();
            const wchar_t* flag = cmd != nullptr ? std::wcsstr (cmd, exeFlag) : nullptr;
            if (flag == nullptr)
                return;
            const auto pid = (uint32_t) std::wcstoul (flag + std::wcslen (exeFlag), nullptr, 10);
            if (pid != 0)
                VolumeWatchdog::watch (pid);
            ExitProcess (0);
        }
    };
    ExeEntryHook exeEntryHook;
}

int VolumeWatchdog::restoreFor (uint32_t hostPid)
{
    const std::wstring file = recoveryFileFor (hostPid);
    auto entries = readRecovery (file);
    if (entries.empty())
        return 0;

    const auto claimed = idsClaimedByOthers (hostPid);
    int restored = 0;

    AudioSessions::visitSessions ([&] (const SessionInfo& s) -> std::optional<float>
    {
        auto it = entries.find (s.sessionId);
        if (it == entries.end() || claimed.count (s.sessionId) != 0)
            return std::nullopt;

        const float original = it->second;
        entries.erase (it);
        if (s.volume > duckedThreshold)
            return std::nullopt;   // the user (or someone) already changed it
        ++restored;
        return original;
    });

    // Sessions not open right now stay in the file; the next plugin instance
    // merges files of dead processes and restores them when they show up.
    writeRecovery (file, entries);
    return restored;
}

void VolumeWatchdog::watch (uint32_t hostPid)
{
    if (HANDLE h = OpenProcess (SYNCHRONIZE, FALSE, hostPid))
    {
        WaitForSingleObject (h, INFINITE);
        CloseHandle (h);
    }
    else if (AudioSessions::isProcessAlive (hostPid))
    {
        return; // cannot wait on it: leave recovery to the next plugin instance
    }

    // Give Windows a moment to tear down the dead process's sessions.
    Sleep (300);
    restoreFor (hostPid);
}

void VolumeWatchdog::ensureRunning()
{
    static std::once_flag once;
    std::call_once (once, []
    {
        const HMODULE self = thisModule();
        const std::wstring module = modulePath (self);
        if (module.empty())
            return;

        const std::wstring pid = std::to_wstring (GetCurrentProcessId());
        std::wstring app, cmd;

        if (self == GetModuleHandleW (nullptr))
        {
            app = module;
            cmd = L"\"" + module + L"\" " + exeFlag + L" " + pid;
        }
        else
        {
            wchar_t sys[MAX_PATH] {};
            GetSystemDirectoryW (sys, MAX_PATH);
            app = std::wstring (sys) + L"\\rundll32.exe";
            cmd = L"\"" + app + L"\" \"" + module + L"\",A2DVolumeWatchdog " + pid;
        }

        STARTUPINFOW si { sizeof (si) };
        PROCESS_INFORMATION pi {};
        // Break away from the host's job object if allowed, so a job that kills
        // the host's children cannot take the watchdog down with it.
        BOOL ok = CreateProcessW (app.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                                  CREATE_NO_WINDOW | CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr, &si, &pi);
        if (! ok)
            ok = CreateProcessW (app.c_str(), cmd.data(), nullptr, nullptr, FALSE,
                                 CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
        if (ok)
        {
            CloseHandle (pi.hThread);
            CloseHandle (pi.hProcess);
        }
    });
}

} // namespace a2d

// rundll32 entry point for the plugin DLL build:
//   rundll32.exe "<path>\App2DAW Link.vst3",A2DVolumeWatchdog <host pid>
extern "C" __declspec (dllexport) void CALLBACK A2DVolumeWatchdog (HWND, HINSTANCE, LPSTR cmdLine, int)
{
    const auto pid = cmdLine != nullptr ? (uint32_t) std::strtoul (cmdLine, nullptr, 10) : 0u;
    if (pid != 0)
        a2d::VolumeWatchdog::watch (pid);
}
