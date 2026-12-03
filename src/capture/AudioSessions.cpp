#include "AudioSessions.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include <dwmapi.h>

#include <algorithm>
#include <functional>
#include <map>
#include <unordered_map>

#pragma comment(lib, "version.lib")
#pragma comment(lib, "dwmapi.lib")

namespace a2d
{

namespace
{
    template <typename T>
    struct ComPtr
    {
        T* p = nullptr;
        ~ComPtr() { if (p) p->Release(); }
        T** operator&() { return &p; }
        T* operator->() const { return p; }
        explicit operator bool() const { return p != nullptr; }
    };

    struct ComScope
    {
        HRESULT hr;
        ComScope() : hr (CoInitializeEx (nullptr, COINIT_MULTITHREADED)) {}
        ~ComScope() { if (SUCCEEDED (hr)) CoUninitialize(); }
    };

    struct ProcInfo { uint32_t parent; std::wstring exe; };

    std::unordered_map<uint32_t, ProcInfo> snapshotProcesses()
    {
        std::unordered_map<uint32_t, ProcInfo> procs;
        HANDLE snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return procs;

        PROCESSENTRY32W pe { sizeof (pe) };
        if (Process32FirstW (snap, &pe))
        {
            do procs[pe.th32ProcessID] = { pe.th32ParentProcessID, pe.szExeFile };
            while (Process32NextW (snap, &pe));
        }
        CloseHandle (snap);
        return procs;
    }

    bool equalsNoCase (const std::wstring& a, const std::wstring& b)
    {
        return _wcsicmp (a.c_str(), b.c_str()) == 0;
    }

    uint32_t rootOf (uint32_t pid, const std::unordered_map<uint32_t, ProcInfo>& procs)
    {
        auto it = procs.find (pid);
        if (it == procs.end()) return pid;
        const std::wstring exe = it->second.exe;
        uint32_t current = pid;

        for (int guard = 0; guard < 64; ++guard)
        {
            auto self = procs.find (current);
            if (self == procs.end()) break;
            auto parent = procs.find (self->second.parent);
            if (parent == procs.end() || parent->first == current || ! equalsNoCase (parent->second.exe, exe))
                break;
            current = parent->first;
        }
        return current;
    }

    std::wstring fileDescriptionOf (uint32_t pid)
    {
        HANDLE h = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (h == nullptr) return {};
        wchar_t path[MAX_PATH * 2];
        DWORD len = (DWORD) std::size (path);
        std::wstring result;
        if (QueryFullProcessImageNameW (h, 0, path, &len))
        {
            DWORD dummy = 0;
            const DWORD size = GetFileVersionInfoSizeW (path, &dummy);
            if (size > 0)
            {
                std::vector<BYTE> data (size);
                if (GetFileVersionInfoW (path, 0, size, data.data()))
                {
                    struct LangCp { WORD lang, cp; }* trans = nullptr;
                    UINT tlen = 0;
                    if (VerQueryValueW (data.data(), L"\\VarFileInfo\\Translation", (void**) &trans, &tlen) && tlen >= sizeof (LangCp))
                    {
                        wchar_t key[64];
                        swprintf_s (key, L"\\StringFileInfo\\%04x%04x\\FileDescription", trans[0].lang, trans[0].cp);
                        wchar_t* desc = nullptr;
                        UINT dlen = 0;
                        if (VerQueryValueW (data.data(), key, (void**) &desc, &dlen) && dlen > 1)
                            result = desc;
                    }
                }
            }
        }
        CloseHandle (h);
        return result;
    }

    // PIDs owning a visible, uncloaked, titled top-level app window.
    std::vector<uint32_t> pidsWithVisibleWindows()
    {
        std::vector<uint32_t> pids;
        EnumWindows ([] (HWND hwnd, LPARAM lp) -> BOOL
        {
            if (! IsWindowVisible (hwnd) || GetWindow (hwnd, GW_OWNER) != nullptr)
                return TRUE;
            if ((GetWindowLongW (hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0)
                return TRUE;
            if (GetWindowTextLengthW (hwnd) == 0)
                return TRUE;
            DWORD cloaked = 0;
            if (SUCCEEDED (DwmGetWindowAttribute (hwnd, DWMWA_CLOAKED, &cloaked, sizeof (cloaked))) && cloaked != 0)
                return TRUE;
            DWORD pid = 0;
            GetWindowThreadProcessId (hwnd, &pid);
            if (pid != 0)
                reinterpret_cast<std::vector<uint32_t>*> (lp)->push_back (pid);
            return TRUE;
        }, reinterpret_cast<LPARAM> (&pids));
        return pids;
    }

    bool isShellProcess (const std::wstring& exe)
    {
        for (auto* name : { L"explorer.exe", L"ApplicationFrameHost.exe", L"TextInputHost.exe",
                            L"SystemSettings.exe", L"ShellExperienceHost.exe", L"StartMenuExperienceHost.exe",
                            L"SearchHost.exe", L"LockApp.exe" })
            if (_wcsicmp (exe.c_str(), name) == 0)
                return true;
        return false;
    }

    // Calls fn(sessionControl2, pid, isActive, isSystemSounds) for every session on every active render device.
    void forEachSession (const std::function<void (IAudioSessionControl2*, uint32_t, bool, bool)>& fn, bool includeSystemSounds = false)
    {
        ComPtr<IMMDeviceEnumerator> enumerator;
        if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      __uuidof (IMMDeviceEnumerator), (void**) &enumerator)))
            return;

        ComPtr<IMMDeviceCollection> devices;
        if (FAILED (enumerator->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &devices)))
            return;

        UINT count = 0;
        devices->GetCount (&count);
        for (UINT d = 0; d < count; ++d)
        {
            ComPtr<IMMDevice> device;
            if (FAILED (devices->Item (d, &device))) continue;

            ComPtr<IAudioSessionManager2> manager;
            if (FAILED (device->Activate (__uuidof (IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**) &manager)))
                continue;

            ComPtr<IAudioSessionEnumerator> sessions;
            if (FAILED (manager->GetSessionEnumerator (&sessions))) continue;

            int n = 0;
            sessions->GetCount (&n);
            for (int i = 0; i < n; ++i)
            {
                ComPtr<IAudioSessionControl> ctl;
                if (FAILED (sessions->GetSession (i, &ctl))) continue;
                ComPtr<IAudioSessionControl2> ctl2;
                if (FAILED (ctl->QueryInterface (__uuidof (IAudioSessionControl2), (void**) &ctl2))) continue;
                const bool isSystem = ctl2->IsSystemSoundsSession() == S_OK;
                if (isSystem && ! includeSystemSounds) continue;

                DWORD pid = 0;
                if (FAILED (ctl2->GetProcessId (&pid)) && ! isSystem) continue;
                if (pid == 0 && ! isSystem) continue;

                AudioSessionState st = AudioSessionStateInactive;
                ctl2->GetState (&st);
                fn (ctl2.p, pid, st == AudioSessionStateActive, isSystem);
            }
        }
    }
}

std::wstring AudioSessions::exeNameOf (uint32_t pid)
{
    auto procs = snapshotProcesses();
    auto it = procs.find (pid);
    return it != procs.end() ? it->second.exe : std::wstring();
}

uint32_t AudioSessions::resolveRootPid (uint32_t pid)
{
    return rootOf (pid, snapshotProcesses());
}

std::vector<AudioApp> AudioSessions::listApps()
{
    ComScope com;
    const auto procs = snapshotProcesses();
    const DWORD self = GetCurrentProcessId();

    std::map<uint32_t, AudioApp> byRoot;
    forEachSession ([&] (IAudioSessionControl2*, uint32_t pid, bool active, bool)
    {
        const uint32_t root = rootOf (pid, procs);
        if (root == self || pid == self) return;
        auto& app = byRoot[root];
        app.rootPid = root;
        app.hasSession = true;
        app.isActive = app.isActive || active;
        if (app.exeName.empty())
        {
            auto it = procs.find (root);
            if (it != procs.end()) app.exeName = it->second.exe;
        }
    });

    const uint32_t selfRoot = rootOf (self, procs);
    for (auto pid : pidsWithVisibleWindows())
    {
        const uint32_t root = rootOf (pid, procs);
        if (root == self || root == selfRoot || pid == self || byRoot.count (root) != 0)
            continue;
        auto it = procs.find (root);
        if (it == procs.end() || isShellProcess (it->second.exe))
            continue;
        auto& app = byRoot[root];
        app.rootPid = root;
        app.exeName = it->second.exe;
    }

    // One entry per executable (e.g. two windows of the same app with
    // separate process trees): keep the one that has audio.
    std::map<std::wstring, uint32_t> firstByExe;
    for (auto it = byRoot.begin(); it != byRoot.end();)
    {
        std::wstring key = it->second.exeName;
        for (auto& ch : key) ch = (wchar_t) towlower (ch);
        auto seen = firstByExe.find (key);
        if (seen == firstByExe.end()) { firstByExe[key] = it->first; ++it; continue; }

        auto& kept = byRoot[seen->second];
        const bool thisBetter = (it->second.isActive && ! kept.isActive) || (it->second.hasSession && ! kept.hasSession);
        if (thisBetter) { seen->second = it->first; byRoot.erase (kept.rootPid); ++it; }
        else            { it = byRoot.erase (it); }
    }

    std::vector<AudioApp> result;
    for (auto& [root, app] : byRoot)
    {
        if (procs.find (root) == procs.end()) continue; // process gone
        app.displayName = fileDescriptionOf (root);
        if (app.displayName.empty()) app.displayName = app.exeName;
        result.push_back (app);
    }

    std::sort (result.begin(), result.end(), [] (const AudioApp& a, const AudioApp& b)
    {
        if (a.isActive != b.isActive) return a.isActive;
        if (a.hasSession != b.hasSession) return a.hasSession;
        return _wcsicmp (a.displayName.c_str(), b.displayName.c_str()) < 0;
    });
    return result;
}

int AudioSessions::setTreeMute (uint32_t rootPid, bool mute)
{
    ComScope com;
    const auto procs = snapshotProcesses();
    int touched = 0;

    forEachSession ([&] (IAudioSessionControl2* ctl, uint32_t pid, bool, bool)
    {
        if (rootOf (pid, procs) != rootPid) return;
        ComPtr<ISimpleAudioVolume> vol;
        if (SUCCEEDED (ctl->QueryInterface (__uuidof (ISimpleAudioVolume), (void**) &vol)))
            if (SUCCEEDED (vol->SetMute (mute ? TRUE : FALSE, nullptr)))
                ++touched;
    });
    return touched;
}

void AudioSessions::visitSessions (const std::function<std::optional<float> (const SessionInfo&)>& decide)
{
    ComScope com;
    const auto procs = snapshotProcesses();

    forEachSession ([&] (IAudioSessionControl2* ctl, uint32_t pid, bool active, bool isSystem)
    {
        SessionInfo info;
        info.isSystemSounds = isSystem;
        info.pid = pid;
        info.rootPid = rootOf (pid, procs);
        info.active = active;
        if (auto it = procs.find (pid); it != procs.end()) info.exeName = it->second.exe;

        LPWSTR id = nullptr;
        if (SUCCEEDED (ctl->GetSessionIdentifier (&id)) && id != nullptr)
        {
            info.sessionId = id;
            CoTaskMemFree (id);
        }

        ComPtr<ISimpleAudioVolume> vol;
        if (FAILED (ctl->QueryInterface (__uuidof (ISimpleAudioVolume), (void**) &vol)))
            return;

        BOOL m = FALSE;
        vol->GetMasterVolume (&info.volume);
        vol->GetMute (&m);
        info.muted = m != FALSE;

        if (auto newVolume = decide (info))
            vol->SetMasterVolume (std::clamp (*newVolume, 0.0f, 1.0f), nullptr);
    }, true);
}

bool AudioSessions::isProcessAlive (uint32_t pid)
{
    if (pid == 0) return false;
    HANDLE h = OpenProcess (PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h == nullptr) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess (h, &code) && code == STILL_ACTIVE;
    CloseHandle (h);
    return alive;
}

uint32_t AudioSessions::findAppRootPid (const std::wstring& exeName)
{
    if (exeName.empty()) return 0;

    for (auto& app : listApps())           // sorted: active first
        if (equalsNoCase (app.exeName, exeName))
            return app.rootPid;

    const auto procs = snapshotProcesses();  // running, but no audio session yet
    for (auto& [pid, info] : procs)
        if (equalsNoCase (info.exe, exeName))
            return rootOf (pid, procs);
    return 0;
}

int AudioSessions::setTreeVolume (uint32_t rootPid, float volume)
{
    ComScope com;
    const auto procs = snapshotProcesses();
    int touched = 0;
    volume = std::clamp (volume, 0.0f, 1.0f);

    forEachSession ([&] (IAudioSessionControl2* ctl, uint32_t pid, bool, bool)
    {
        if (rootOf (pid, procs) != rootPid) return;
        ComPtr<ISimpleAudioVolume> vol;
        if (SUCCEEDED (ctl->QueryInterface (__uuidof (ISimpleAudioVolume), (void**) &vol)))
            if (SUCCEEDED (vol->SetMasterVolume (volume, nullptr)))
                ++touched;
    });
    return touched;
}

float AudioSessions::getTreeVolume (uint32_t rootPid)
{
    ComScope com;
    const auto procs = snapshotProcesses();
    float result = -1.0f;

    forEachSession ([&] (IAudioSessionControl2* ctl, uint32_t pid, bool, bool)
    {
        if (result >= 0.0f || rootOf (pid, procs) != rootPid) return;
        ComPtr<ISimpleAudioVolume> vol;
        float v = 0.0f;
        if (SUCCEEDED (ctl->QueryInterface (__uuidof (ISimpleAudioVolume), (void**) &vol))
             && SUCCEEDED (vol->GetMasterVolume (&v)))
            result = v;
    });
    return result;
}

} // namespace a2d
