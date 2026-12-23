#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <math.h>
#include <stdio.h>
static IAudioClient *ac[3]; static IAudioCaptureClient *cc[3]; static WAVEFORMATEX *wf[3];
int main(int argc, char **argv) {
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *en; CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en);
    for (int fl = 0; fl < 2; fl++) { IMMDeviceCollection *c; UINT n; IMMDeviceEnumerator_EnumAudioEndpoints(en, fl, 15, &c); IMMDeviceCollection_GetCount(c, &n);
        for (UINT i = 0; i < n; i++) { IMMDevice *d; IPropertyStore *ps; PROPVARIANT v; DWORD st; PropVariantInit(&v); IMMDeviceCollection_Item(c, i, &d); IMMDevice_GetState(d, &st); IMMDevice_OpenPropertyStore(d, STGM_READ, &ps); IPropertyStore_GetValue(ps, &PKEY_Device_FriendlyName, &v); printf("%s %ls state %lu\n", fl ? "capture" : "render", v.vt == VT_LPWSTR ? v.pwszVal : L"?", st); } }
    const char *name[3] = { "loopback", "loopback+event", "capture" };
    for (int i = 0; i < 3; i++) {
        IMMDevice *d = NULL; HRESULT a = IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, i == 2 ? eCapture : eRender, eConsole, &d), b = -1, s = -1;
        if (a == S_OK) { IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac[i]); IAudioClient_GetMixFormat(ac[i], &wf[i]);
            b = IAudioClient_Initialize(ac[i], 0, i == 2 ? 0 : i == 1 ? 0x20000 | 0x40000 : 0x20000, i == 1 ? 0 : 10000000, 0, wf[i], NULL);
            if (b == S_OK) { if (i == 1) IAudioClient_SetEventHandle(ac[i], CreateEventW(NULL, 0, 0, NULL)); IAudioClient_GetService(ac[i], &IID_IAudioCaptureClient, (void **)&cc[i]); s = IAudioClient_Start(ac[i]); } }
        printf("%s: endpoint %08lx init %08lx start %08lx\n", name[i], a, b, s);
    }
    for (int round = 0; round < 3; round++) {
        IMMDevice *d; IAudioClient *r; IAudioRenderClient *rc; WAVEFORMATEX *f; UINT32 sz; BYTE *p;
        IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &d); IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&r); IAudioClient_GetMixFormat(r, &f);
        IAudioClient_Initialize(r, 0, 0, 10000000, 0, f, NULL); IAudioClient_GetBufferSize(r, &sz); IAudioClient_GetService(r, &IID_IAudioRenderClient, (void **)&rc);
        UINT32 n = round == 0 ? f->nSamplesPerSec / 5 : f->nSamplesPerSec * 9 / 10; if (n > sz) n = sz;
        IAudioRenderClient_GetBuffer(rc, n, &p); for (UINT32 k = 0; k < n * f->nChannels; k++) ((float *)p)[k] = 0.6f * (float)sin((k / f->nChannels) * 0.1309); IAudioRenderClient_ReleaseBuffer(rc, n, 0); IAudioClient_Start(r);
        UINT32 frames[3] = {0}, sil[3] = {0}, packs[3] = {0}; float peak[3] = {0};
        for (int t = 0; t < 120; t++) { Sleep(10); for (int i = 0; i < 3; i++) if (cc[i]) { UINT32 m; BYTE *q; DWORD fl; while (IAudioCaptureClient_GetBuffer(cc[i], &q, &m, &fl, NULL, NULL) == S_OK) { packs[i]++; frames[i] += m; if (fl & 2) sil[i]++; else for (UINT32 k = 0; k < m * wf[i]->nChannels; k++) { float x = fabsf(((float *)q)[k]); if (x > peak[i]) peak[i] = x; } IAudioCaptureClient_ReleaseBuffer(cc[i], m); } } }
        for (int i = 0; i < 3; i++) printf("round %d %s: packets %u frames %u silent %u peak %.3f\n", round, name[i], packs[i], frames[i], sil[i], peak[i]);
        IAudioClient_Stop(r); IAudioClient_Release(r);
    }
    return 0;
}
