// Shows a white flash and plays a short tone at the same moment, several times, and prints when each really happened.
// Usage: flas.exe <count>. Lines: "FLASH <unix seconds> TONE <unix seconds>"; TONE 0 when there is no playback device.
// Between two tones the stream is closed, so Windows sends the recorder nothing at all, as when a game is silent.
#define COBJMACROS
#include <windows.h>
#include <dwmapi.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static const GUID METER = { 0xC02216F6, 0x8C67, 0x4B5B, { 0x9D, 0x00, 0xD0, 0x08, 0xE7, 0x3E, 0x00, 0x64 } };   // IAudioMeterInformation
typedef struct Meter { const struct { void *QueryInterface, *AddRef; ULONG (STDMETHODCALLTYPE *Release)(struct Meter *); HRESULT (STDMETHODCALLTYPE *GetPeakValue)(struct Meter *, float *); } *lpVtbl; } Meter;
static COLORREF color = RGB(0, 0, 0);
static LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r);
        HBRUSH b = CreateSolidBrush(color); FillRect(dc, &r, b); DeleteObject(b); EndPaint(h, &ps); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static double Unix(void) {
    FILETIME ft; GetSystemTimePreciseAsFileTime(&ft);
    return (double)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) - 116444736000000000ULL) / 1e7;
}
static double Ticks(void) { LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f); return (double)t.QuadPart / f.QuadPart; }
static void Pump(int ms) {
    DWORD end = GetTickCount() + ms; MSG m;
    while ((int)(end - GetTickCount()) > 0) { while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(2); }
}
// The virtual device may start muted or quiet: full volume, and a line about it for the log.
static void Loud(IMMDevice *dev, const WAVEFORMATEX *wf, Meter **meter) {
    IAudioEndpointVolume *v = NULL; float was = -1; BOOL mute = 0;
    if (SUCCEEDED(IMMDevice_Activate(dev, &IID_IAudioEndpointVolume, CLSCTX_ALL, NULL, (void **)&v))) {
        IAudioEndpointVolume_GetMasterVolumeLevelScalar(v, &was); IAudioEndpointVolume_GetMute(v, &mute);
        IAudioEndpointVolume_SetMute(v, FALSE, NULL); IAudioEndpointVolume_SetMasterVolumeLevelScalar(v, 1, NULL); IAudioEndpointVolume_Release(v);
    }
    IMMDevice_Activate(dev, &METER, CLSCTX_ALL, NULL, (void **)meter);
    printf("DEVICE %lu Hz %u ch %u bit volume %.2f mute %d\n", wf->nSamplesPerSec, wf->nChannels, wf->wBitsPerSample, was, mute);
}
static void Paint(HWND h, COLORREF c) { color = c; InvalidateRect(h, NULL, FALSE); UpdateWindow(h); GdiFlush(); DwmFlush(); }

int main(int argc, char **argv) {
    int count = argc > 1 ? atoi(argv[1]) : 4;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    WNDCLASSW wc = { 0 }; wc.lpfnWndProc = Proc; wc.lpszClassName = L"VDFlash"; wc.hInstance = GetModuleHandleW(NULL); RegisterClassW(&wc);
    HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"VDFlash", L"", WS_POPUP, 0, 0, 320, 240, NULL, NULL, wc.hInstance, NULL);
    ShowWindow(h, SW_SHOWNOACTIVATE); Paint(h, RGB(0, 0, 0)); Pump(1500);
    for (int i = 0; i < count; i++) {
        IMMDeviceEnumerator *en = NULL; IMMDevice *dev = NULL; IAudioClient *ac = NULL; IAudioRenderClient *rc = NULL; IAudioClock *ck = NULL; Meter *meter = NULL;
        WAVEFORMATEX *wf = NULL; UINT32 size = 0; double toneAt = 0; HRESULT hr;
        hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en);
        if (SUCCEEDED(hr)) hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev);
        if (SUCCEEDED(hr)) hr = IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac);
        if (SUCCEEDED(hr)) hr = IAudioClient_GetMixFormat(ac, &wf);
        if (SUCCEEDED(hr)) Loud(dev, wf, &meter);
        if (SUCCEEDED(hr)) hr = IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED, 0, 5000000, 0, wf, NULL);
        if (SUCCEEDED(hr)) hr = IAudioClient_GetBufferSize(ac, &size);
        if (SUCCEEDED(hr)) hr = IAudioClient_GetService(ac, &IID_IAudioRenderClient, (void **)&rc);
        if (SUCCEEDED(hr)) hr = IAudioClient_GetService(ac, &IID_IAudioClock, (void **)&ck);
        if (SUCCEEDED(hr)) {
            BYTE *p; UINT32 n = wf->nSamplesPerSec / 5; if (n > size) n = size;
            hr = IAudioRenderClient_GetBuffer(rc, n, &p);
            if (SUCCEEDED(hr)) {
                for (UINT32 k = 0; k < n; k++) for (int c = 0; c < wf->nChannels; c++) ((float *)p)[k * wf->nChannels + c] = (float)(0.6 * sin(k * 6.28318530718 * 1000 / wf->nSamplesPerSec));
                IAudioRenderClient_ReleaseBuffer(rc, n, 0); hr = IAudioClient_Start(ac);
            }
        }
        Paint(h, RGB(255, 255, 255));
        double flash = Unix();
        if (SUCCEEDED(hr)) {
            UINT64 f = 1, pos = 0, q = 0; IAudioClock_GetFrequency(ck, &f);
            for (int k = 0; k < 60 && !pos; k++) { Sleep(2); if (FAILED(IAudioClock_GetPosition(ck, &pos, &q))) break; }
            if (pos) toneAt = Unix() - (Ticks() - (double)q / 1e7) - (double)pos / f;
        }
        printf("FLASH %.4f TONE %.4f\n", flash, toneAt);
        Pump(80);
        float peak = -1; if (meter) { meter->lpVtbl->GetPeakValue(meter, &peak); meter->lpVtbl->Release(meter); }
        printf("PEAK %.3f hr %08lx\n", peak, (unsigned long)hr); fflush(stdout);
        Pump(220); Paint(h, RGB(0, 0, 0)); Pump(300);
        if (ac) IAudioClient_Stop(ac);
        if (ck) IAudioClock_Release(ck);
        if (rc) IAudioRenderClient_Release(rc);
        if (ac) IAudioClient_Release(ac);
        CoTaskMemFree(wf);
        if (dev) IMMDevice_Release(dev);
        if (en) IMMDeviceEnumerator_Release(en);
        Pump(1500);
    }
    return 0;
}
