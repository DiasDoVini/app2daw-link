#include "ProcessLoopbackCapture.h"

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ksmedia.h>

#include <cmath>
#include <cstdio>
#include <vector>

#pragma comment(lib, "mmdevapi.lib")
#pragma comment(lib, "ole32.lib")

namespace a2d
{

namespace
{
    // Completion handler for ActivateAudioInterfaceAsync. Must be agile
    // (implements IAgileObject) or activation fails with E_ILLEGAL_METHOD_CALL.
    class ActivationHandler final : public IActivateAudioInterfaceCompletionHandler,
                                    public IAgileObject
    {
    public:
        ActivationHandler() { done = CreateEventW (nullptr, TRUE, FALSE, nullptr); }
        ~ActivationHandler() { CloseHandle (done); }

        ULONG STDMETHODCALLTYPE AddRef() override  { return (ULONG) InterlockedIncrement (&refs); }
        ULONG STDMETHODCALLTYPE Release() override
        {
            const auto r = InterlockedDecrement (&refs);
            if (r == 0) delete this;
            return (ULONG) r;
        }

        HRESULT STDMETHODCALLTYPE QueryInterface (REFIID riid, void** out) override
        {
            if (riid == __uuidof (IUnknown) || riid == __uuidof (IActivateAudioInterfaceCompletionHandler))
                *out = static_cast<IActivateAudioInterfaceCompletionHandler*> (this);
            else if (riid == __uuidof (IAgileObject))
                *out = static_cast<IAgileObject*> (this);
            else
            {
                *out = nullptr;
                return E_NOINTERFACE;
            }
            AddRef();
            return S_OK;
        }

        HRESULT STDMETHODCALLTYPE ActivateCompleted (IActivateAudioInterfaceAsyncOperation* op) override
        {
            HRESULT activateHr = E_FAIL;
            IUnknown* unk = nullptr;
            result = op->GetActivateResult (&activateHr, &unk);
            if (SUCCEEDED (result)) result = activateHr;
            if (SUCCEEDED (result) && unk != nullptr)
                result = unk->QueryInterface (__uuidof (IAudioClient), (void**) &client);
            if (unk != nullptr) unk->Release();
            SetEvent (done);
            return S_OK;
        }

        HANDLE done = nullptr;
        HRESULT result = E_PENDING;
        IAudioClient* client = nullptr; // caller takes ownership

    private:
        LONG refs = 1;
    };

    template <typename T>
    void safeRelease (T*& p)
    {
        if (p != nullptr) { p->Release(); p = nullptr; }
    }
}

ProcessLoopbackCapture::ProcessLoopbackCapture()
{
    // Allocated once and never resized: the audio thread may read it at any time.
    ring.allocate (1 << 17); // ~2.7 s at 48 kHz, ~0.7 s at 192 kHz
}

ProcessLoopbackCapture::~ProcessLoopbackCapture()
{
    stop();
}

void ProcessLoopbackCapture::start (uint32_t processId, Mode m, uint32_t sampleRate)
{
    stop();
    pid = processId;
    mode = m;
    rate = sampleRate;
    generation.fetch_add (1); // tells the consumer to drop stale audio and re-prime
    state = State::starting;
    shouldRun = true;
    worker = std::thread ([this] { threadMain(); });
}

void ProcessLoopbackCapture::stop()
{
    shouldRun = false;
    if (worker.joinable())
        worker.join();
    if (state != State::failed)
        state = State::stopped;
    capturePeak = 0.0f;
}

std::string ProcessLoopbackCapture::getLastError() const
{
    std::lock_guard<std::mutex> l (errLock);
    return lastError;
}

void ProcessLoopbackCapture::setError (const char* what, long hr)
{
    char buf[256];
    std::snprintf (buf, sizeof (buf), "%s (hr=0x%08lX)", what, (unsigned long) hr);
    {
        std::lock_guard<std::mutex> l (errLock);
        lastError = buf;
    }
    state = State::failed;
}

void ProcessLoopbackCapture::threadMain()
{
    const HRESULT coHr = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);

    IAudioClient* client = nullptr;
    IAudioCaptureClient* capture = nullptr;
    HANDLE packetEvent = CreateEventW (nullptr, FALSE, FALSE, nullptr);

    auto cleanup = [&]
    {
        if (client != nullptr) client->Stop();
        safeRelease (capture);
        safeRelease (client);
        if (packetEvent != nullptr) CloseHandle (packetEvent);
        if (SUCCEEDED (coHr)) CoUninitialize();
    };

    // --- Activate the process-loopback virtual device -----------------------
    AUDIOCLIENT_ACTIVATION_PARAMS params {};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = pid;
    params.ProcessLoopbackParams.ProcessLoopbackMode = (mode == Mode::includeProcessTree)
        ? PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE
        : PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;

    PROPVARIANT pv {};
    pv.vt = VT_BLOB;
    pv.blob.cbSize = sizeof (params);
    pv.blob.pBlobData = reinterpret_cast<BYTE*> (&params);

    auto* handler = new ActivationHandler();
    IActivateAudioInterfaceAsyncOperation* op = nullptr;
    HRESULT hr = ActivateAudioInterfaceAsync (VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK,
                                              __uuidof (IAudioClient), &pv, handler, &op);
    if (FAILED (hr))
    {
        handler->Release();
        setError ("ActivateAudioInterfaceAsync failed", hr);
        cleanup();
        return;
    }

    WaitForSingleObject (handler->done, 5000);
    hr = handler->result;
    client = handler->client;
    handler->client = nullptr;
    safeRelease (op);
    handler->Release();

    if (FAILED (hr) || client == nullptr)
    {
        setError ("Process loopback activation failed (Windows 10 2004+ required)", FAILED (hr) ? hr : E_FAIL);
        cleanup();
        return;
    }

    // --- Initialize: stereo float32 at the host rate ------------------------
    WAVEFORMATEXTENSIBLE fmt {};
    fmt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    fmt.Format.nChannels = 2;
    fmt.Format.nSamplesPerSec = rate;
    fmt.Format.wBitsPerSample = 32;
    fmt.Format.nBlockAlign = 2 * 4;
    fmt.Format.nAvgBytesPerSec = rate * fmt.Format.nBlockAlign;
    fmt.Format.cbSize = sizeof (WAVEFORMATEXTENSIBLE) - sizeof (WAVEFORMATEX);
    fmt.Samples.wValidBitsPerSample = 32;
    fmt.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    fmt.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;

    // Process loopback ignores the requested buffer duration and uses its own
    // small period; pass 20 ms anyway.
    hr = client->Initialize (AUDCLNT_SHAREMODE_SHARED,
                             AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK
                               | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                             200000, 0, &fmt.Format, nullptr);
    if (FAILED (hr))
    {
        // Some builds reject EXTENSIBLE here; retry with plain IEEE float.
        WAVEFORMATEX simple {};
        simple.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        simple.nChannels = 2;
        simple.nSamplesPerSec = rate;
        simple.wBitsPerSample = 32;
        simple.nBlockAlign = 8;
        simple.nAvgBytesPerSec = rate * 8;
        hr = client->Initialize (AUDCLNT_SHAREMODE_SHARED,
                                 AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK
                                   | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                                 200000, 0, &simple, nullptr);
    }
    if (FAILED (hr)) { setError ("IAudioClient::Initialize failed", hr); cleanup(); return; }

    hr = client->SetEventHandle (packetEvent);
    if (FAILED (hr)) { setError ("SetEventHandle failed", hr); cleanup(); return; }

    hr = client->GetService (__uuidof (IAudioCaptureClient), (void**) &capture);
    if (FAILED (hr)) { setError ("GetService(IAudioCaptureClient) failed", hr); cleanup(); return; }

    hr = client->Start();
    if (FAILED (hr)) { setError ("IAudioClient::Start failed", hr); cleanup(); return; }

    state = State::running;

    // --- Capture loop -------------------------------------------------------
    while (shouldRun.load())
    {
        // Process loopback delivers packets only while the target renders;
        // time out so we can notice stop requests.
        WaitForSingleObject (packetEvent, 50);

        UINT32 packetFrames = 0;
        for (;;)
        {
            hr = capture->GetNextPacketSize (&packetFrames);
            if (FAILED (hr) || packetFrames == 0)
                break;

            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            hr = capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr);
            if (FAILED (hr)) break;

            if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr)
            {
                ring.write (nullptr, frames);
                capturePeak.store (0.0f, std::memory_order_relaxed);
            }
            else
            {
                const auto* f = reinterpret_cast<const float*> (data);
                float peak = 0.0f;
                for (UINT32 i = 0; i < frames * 2; ++i)
                    peak = std::max (peak, std::abs (f[i]));
                capturePeak.store (peak, std::memory_order_relaxed);
                ring.write (f, frames);
            }

            capture->ReleaseBuffer (frames);
        }

        if (FAILED (hr))
        {
            setError ("Capture stream error", hr);
            break;
        }
    }

    cleanup();
}

} // namespace a2d
