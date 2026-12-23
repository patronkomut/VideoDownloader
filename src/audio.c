// VideoDownloader - ses yakalama (WASAPI): bilgisayar sesi (loopback) + mikrofon
// İkisini 48 kHz / stereo / float'a çevirip karıştırır ve bir boruya (ffmpeg girişi) yazar.
#include "common.h"
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ks.h>
#include <ksmedia.h>
#include <mmsystem.h>

#define OUT_RATE 48000
#define RING_FRAMES (OUT_RATE * 2)   // 2 sn

typedef struct {
    IAudioClient *ac;
    IAudioCaptureClient *cc;
    int ch, rate, isFloat, bits;
    float *ring;            // stereo float, OUT_RATE
    int rlen;               // ringdeki kare sayısı
    double rpos;            // yeniden örnekleme konumu (-1: önceki paketin son örneği)
    double err;             // zaman damgasına göre ortalama sapma (kare)
    BOOL slew;              // sapma, ses hızı fark edilmeyecek kadar değiştirilerek kapatılıyor
    BOOL placed;            // en az bir paket yerleştirildi
    BOOL loop;              // bilgisayar sesi (geri döngü)
    float lastL, lastR;
    wchar_t id[256];        // açılan aygıt
    BOOL dead;              // aygıt çıkarıldı ya da biçimi değişti
} Src;

typedef struct {
    BOOL sys, mic;
    wchar_t micId[256];
    HANDLE pipe;
    HANDLE ready;              // ffmpeg ilk karenin zamanını bildirince işaretlenir
    volatile double *vStart;   // ilk karenin saat zamanı (Unix sn)
    volatile double aStart;    // sesin ilk örneğinin saat zamanı (Unix sn)
    HANDLE started;
    volatile BOOL stop;
    HANDLE thread;
    float micGain, sysGain;
} AudCtx;

static AudCtx A;

// ---------- cihaz listesi ----------
int AudListMics(wchar_t names[][128], wchar_t ids[][256], int max) {
    IMMDeviceEnumerator *en = NULL;
    int n = 0;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en))) return 0;
    IMMDeviceCollection *col = NULL;
    if (SUCCEEDED(en->lpVtbl->EnumAudioEndpoints(en, eCapture, DEVICE_STATE_ACTIVE, &col))) {
        UINT cnt = 0; col->lpVtbl->GetCount(col, &cnt);
        for (UINT i = 0; i < cnt && n < max; i++) {
            IMMDevice *d = NULL;
            if (FAILED(col->lpVtbl->Item(col, i, &d))) continue;
            LPWSTR id = NULL;
            d->lpVtbl->GetId(d, &id);
            IPropertyStore *ps = NULL;
            names[n][0] = 0;
            if (SUCCEEDED(d->lpVtbl->OpenPropertyStore(d, STGM_READ, &ps))) {
                PROPVARIANT pv; PropVariantInit(&pv);
                if (SUCCEEDED(ps->lpVtbl->GetValue(ps, &PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) lstrcpynW(names[n], pv.pwszVal, 128);
                PropVariantClear(&pv);
                ps->lpVtbl->Release(ps);
            }
            if (id) { lstrcpynW(ids[n], id, 256); CoTaskMemFree(id); }
            if (!names[n][0]) lstrcpyW(names[n], TR(L"Mikrofon"));
            n++;
            d->lpVtbl->Release(d);
        }
        col->lpVtbl->Release(col);
    }
    en->lpVtbl->Release(en);
    return n;
}

// ---------- kaynak aç ----------
static BOOL OpenSrc(Src *s, BOOL loopback, const wchar_t *id) {
    memset(s, 0, sizeof(*s));
    s->loop = loopback;
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en))) return FALSE;
    HRESULT hr;
    if (loopback) hr = en->lpVtbl->GetDefaultAudioEndpoint(en, eRender, eConsole, &dev);
    else if (id && id[0]) hr = en->lpVtbl->GetDevice(en, id, &dev);
    else hr = en->lpVtbl->GetDefaultAudioEndpoint(en, eCapture, eConsole, &dev);
    en->lpVtbl->Release(en);
    if (FAILED(hr) || !dev) return FALSE;
    { LPWSTR did = NULL; if (SUCCEEDED(dev->lpVtbl->GetId(dev, &did)) && did) { lstrcpynW(s->id, did, 256); CoTaskMemFree(did); } }
    hr = dev->lpVtbl->Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&s->ac);
    dev->lpVtbl->Release(dev);
    if (FAILED(hr)) return FALSE;
    WAVEFORMATEX *wf = NULL;
    if (FAILED(s->ac->lpVtbl->GetMixFormat(s->ac, &wf))) return FALSE;
    s->ch = wf->nChannels; s->rate = wf->nSamplesPerSec; s->bits = wf->wBitsPerSample;
    s->isFloat = (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
    if (!s->ch || !s->rate || (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->cbSize < 22)) { CoTaskMemFree(wf); return FALSE; }
    if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        WAVEFORMATEXTENSIBLE *x = (WAVEFORMATEXTENSIBLE *)wf;
        s->isFloat = IsEqualGUID(&x->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
    }
    hr = s->ac->lpVtbl->Initialize(s->ac, AUDCLNT_SHAREMODE_SHARED, loopback ? AUDCLNT_STREAMFLAGS_LOOPBACK : 0, 10000000, 0, wf, NULL);
    CoTaskMemFree(wf);
    if (FAILED(hr)) { s->ac->lpVtbl->Release(s->ac); s->ac = NULL; return FALSE; }
    if (FAILED(s->ac->lpVtbl->GetService(s->ac, &IID_IAudioCaptureClient, (void **)&s->cc))) { s->ac->lpVtbl->Release(s->ac); s->ac = NULL; return FALSE; }
    s->ring = (float *)calloc(RING_FRAMES * 2, sizeof(float));
    if (!s->ring || FAILED(s->ac->lpVtbl->Start(s->ac))) { free(s->ring); s->ring = NULL; return FALSE; }
    return TRUE;
}
static void CloseSrc(Src *s) {
    if (s->ac) s->ac->lpVtbl->Stop(s->ac);
    if (s->cc) s->cc->lpVtbl->Release(s->cc);
    if (s->ac) s->ac->lpVtbl->Release(s->ac);
    free(s->ring);
    memset(s, 0, sizeof(*s));
}
// Kayıt sırasında kulaklık takılıp çıkarılınca Windows sesi başka aygıta geçirir: yeni aygıta bağlan.
static BOOL DefaultMoved(const Src *s, EDataFlow flow) {
    IMMDeviceEnumerator *en = NULL; IMMDevice *dev = NULL; LPWSTR id = NULL; BOOL moved = FALSE;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en))) return FALSE;
    if (SUCCEEDED(en->lpVtbl->GetDefaultAudioEndpoint(en, flow, eConsole, &dev)) && dev) {
        if (SUCCEEDED(dev->lpVtbl->GetId(dev, &id)) && id) { moved = lstrcmpW(id, s->id) != 0; CoTaskMemFree(id); }
        dev->lpVtbl->Release(dev);
    }
    en->lpVtbl->Release(en);
    return moved;
}
static void Reopen(Src *s, BOOL loopback, const wchar_t *id) {
    Src n;
    if (!OpenSrc(&n, loopback, id)) {
        CloseSrc(&n);
        if (loopback || !id || !id[0] || !OpenSrc(&n, FALSE, NULL)) {   // seçili mikrofon yoksa varsayılan mikrofon
            if (!loopback && id && id[0]) CloseSrc(&n);
            if (s->dead) CloseSrc(s);   // sonraki denemede yeniden açılır
            return;
        }
    }
    if (s->ring) { memcpy(n.ring, s->ring, (size_t)s->rlen * 2 * sizeof(float)); n.rlen = s->rlen; }
    CloseSrc(s);
    *s = n;
}
static float Raw(const Src *s, const BYTE *data, UINT32 frame, int c) {
    size_t index = (size_t)frame * s->ch + c;
    if (s->isFloat && s->bits == 32) { float v; memcpy(&v, data + index * 4, 4); return v; }
    if (s->bits == 16) { short v; memcpy(&v, data + index * 2, 2); return v / 32768.0f; }
    if (s->bits == 32) { int v; memcpy(&v, data + index * 4, 4); return v / 2147483648.0f; }
    if (s->bits == 24) {
        const BYTE *p = data + index * 3;
        int v = p[0] | (p[1] << 8) | (p[2] << 16);
        if (v & 0x800000) v -= 0x1000000;
        return v / 8388608.0f;
    }
    return 0;
}
// Bir kareyi stereoya indir. Çok kanallı çıkışta (5.1, 7.1, sanal çevresel ses) konuşmalar orta kanaldadır:
// yalnız ilk iki kanal alınırsa kayıtta duyulmaz.
static void Frame(const Src *s, const BYTE *data, UINT32 i, float *l, float *r) {
    *l = Raw(s, data, i, 0);
    *r = s->ch > 1 ? Raw(s, data, i, 1) : *l;
    if (!s->loop || s->ch < 4) return;
    const float k = 0.7071f;
    int side = 2;
    if (s->ch >= 6) { float c = Raw(s, data, i, 2) * k; *l += c; *r += c; side = 4; }   // 3: bas kanalı, katılmaz
    for (; side + 1 < s->ch && side < 8; side += 2) { *l += Raw(s, data, i, side) * k; *r += Raw(s, data, i, side + 1) * k; }
}
static void AddSilence(Src *s, long long n) {
    if (n > RING_FRAMES - s->rlen) n = RING_FRAMES - s->rlen;
    if (n <= 0) return;
    memset(s->ring + (size_t)s->rlen * 2, 0, (size_t)n * 2 * sizeof(float));
    s->rlen += (int)n;
}
// Paketi kayıttaki yerine koy. at: paketin ilk karesinin, kaydın henüz yazılmamış ilk karesine göre yeri (48 kHz kare).
// Bilgisayarda bir şey çalmazken Windows paket göndermez, kulaklık takılıp çıkarılınca da arada boşluk olur: boşluk kadar
// sessizlik konur. Ses kartının saati bilgisayarınkinden az farklı ilerler; birikmeden, hız en çok binde 2 değiştirilerek kapatılır.
static void Push(Src *s, const BYTE *data, UINT32 n, BOOL silent, double at) {
    const double hard = OUT_RATE * 0.04;
    double base = (double)s->rate / OUT_RATE, e = at - s->rlen;
    long long skip = 0;                     // bu kadar çıkış karesinin zamanı çoktan yazıldı: atla
    if (!s->placed || e > hard || e < -hard) {
        if (e >= 0) AddSilence(s, (long long)(e + 0.5));
        else skip = (long long)(-e + 0.5);
        s->placed = TRUE; s->rpos = 0; s->err = 0; s->slew = FALSE;
    } else {
        s->err += (e - s->err) * 0.05;
        double a = fabs(s->err);
        if (!s->slew && a > OUT_RATE * 0.005) s->slew = TRUE;
        else if (s->slew && a < OUT_RATE * 0.001) { s->slew = FALSE; if (s->rate == OUT_RATE) s->rpos = floor(s->rpos + 0.5); }
    }
    double step = s->slew ? base * (s->err > 0 ? 0.998 : 1.002) : base;
    for (;;) {
        int i0 = (int)floor(s->rpos);
        double f = s->rpos - i0;
        if (i0 + (f > 0) >= (int)n) break;
        s->rpos += step;
        if (skip > 0) { skip--; continue; }
        if (s->rlen >= RING_FRAMES) continue;
        float l0 = 0, r0 = 0, l1 = 0, r1 = 0;
        if (i0 < 0) { l0 = s->lastL; r0 = s->lastR; }
        else if (!silent) Frame(s, data, i0, &l0, &r0);
        if (f > 0 && !silent) Frame(s, data, i0 + 1, &l1, &r1);
        s->ring[s->rlen * 2] = (float)(l0 + (l1 - l0) * f);
        s->ring[s->rlen * 2 + 1] = (float)(r0 + (r1 - r0) * f);
        s->rlen++;
    }
    s->rpos -= n;
    s->lastL = s->lastR = 0;
    if (!silent && n) Frame(s, data, n - 1, &s->lastL, &s->lastR);
}
// Gelen paketleri kayıttaki yerlerine koyar. t0: kaydın sıfır anı (QPC), written: o andan beri yazılmış kare sayısı.
static void Drain(Src *s, long long t0, long long fq, long long written) {
    if (!s->cc || !s->ring || s->dead) return;
    UINT32 pk = 0;
    for (;;) {
        BYTE *data; UINT32 n; DWORD flags; UINT64 when = 0;
        if (FAILED(s->cc->lpVtbl->GetNextPacketSize(s->cc, &pk))) { s->dead = TRUE; break; }
        if (!pk) break;
        if (FAILED(s->cc->lpVtbl->GetBuffer(s->cc, &data, &n, &flags, NULL, &when))) { s->dead = TRUE; break; }
        LARGE_INTEGER now; QueryPerformanceCounter(&now);
        double arrive = (double)(now.QuadPart - t0) / fq - (double)n / s->rate;     // yaklaşık: paket şimdi doldu
        double stamp = (double)when / 1e7 - (double)t0 / fq;                        // Windows'un paketin ilk karesine verdiği an
        // Bazı sanal ses aygıtları damga vermez ya da anlamsız verir
        if (!when || (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) || stamp < arrive - 1.0 || stamp > arrive + 0.2) stamp = arrive;
#ifdef VD_TEST
        if (!s->placed || fabs(stamp * OUT_RATE - written - s->rlen) > OUT_RATE * 0.04) {
            char m[128]; snprintf(m, sizeof(m), "REC sound placed at %.3f s, move %.1f ms, stamp after arrival %.1f ms", stamp, (stamp - (double)(written + s->rlen) / OUT_RATE) * 1000, (stamp - arrive) * 1000); TestLog(m);
        }
#endif
        Push(s, data, n, (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0, stamp * OUT_RATE - written);
        s->cc->lpVtbl->ReleaseBuffer(s->cc, n);
    }
}
static void Discard(Src *s) {
    UINT32 n; BYTE *data; DWORD flags;
    while (s->cc && SUCCEEDED(s->cc->lpVtbl->GetNextPacketSize(s->cc, &n)) && n &&
           s->cc->lpVtbl->GetBuffer(s->cc, &data, &n, &flags, NULL, NULL) == S_OK) s->cc->lpVtbl->ReleaseBuffer(s->cc, n);
    s->rlen = 0;
}
static void Take(Src *s, float *dst, int frames, float gain) {
    int have = s->rlen < frames ? s->rlen : frames;
    for (int i = 0; i < have * 2; i++) dst[i] += s->ring[i] * gain;
    memmove(s->ring, s->ring + have * 2, (s->rlen - have) * 2 * sizeof(float));
    s->rlen -= have;
}

// Yakalama iş parçacığı: cihazları sürekli boşaltır, karıştırır, büyük bir FIFO'ya yazar (asla boruda beklemez).
// Yazıcı iş parçacığı: FIFO'dan ffmpeg borusuna yazar (ffmpeg duraksasa bile yakalama kesilmez).
static CRITICAL_SECTION F_cs; static BOOL F_init = FALSE;
static float *F_buf = NULL; static size_t F_len = 0, F_cap = 0;     // stereo kare
static volatile BOOL F_go = FALSE;
static HANDLE F_writer = NULL;
static void FifoPush(const float *s, int frames) {
    EnterCriticalSection(&F_cs);
    if (F_len + frames > F_cap) {
        size_t nc = F_cap ? F_cap * 2 : OUT_RATE * 4;
        while (nc < F_len + frames) nc *= 2;
        if (nc > (size_t)OUT_RATE * 60) {  // 60 sn'den fazla birikirse en eskiyi at
            size_t drop = F_len + frames - (size_t)OUT_RATE * 30; if (drop > F_len) drop = F_len;
            memmove(F_buf, F_buf + drop * 2, (F_len - drop) * 2 * sizeof(float)); F_len -= drop;
            nc = F_cap ? F_cap : OUT_RATE * 4; while (nc < F_len + frames) nc *= 2;
        }
        if (nc != F_cap) {
            float *next = realloc(F_buf, nc * 2 * sizeof(float));
            if (!next) { LeaveCriticalSection(&F_cs); return; }
            F_buf = next; F_cap = nc;
        }
    }
    memcpy(F_buf + F_len * 2, s, frames * 2 * sizeof(float));
    F_len += frames;
    LeaveCriticalSection(&F_cs);
}
static DWORD WINAPI WriterThread(LPVOID p) {
    (void)p;
    DWORD wr;
    // ffmpeg ilk ekran karesinin saat zamanını bildirene kadar bekle; sesin baş kısmını o ana göre hizala
    long long drop = 0;
    // (AudStop da işaretler: kayıt hiç başlamazsa burada beklenmez)
    if (A.ready && WaitForSingleObject(A.ready, INFINITE) == WAIT_OBJECT_0 && A.vStart && *A.vStart > 0 && A.aStart > 0) {
        double off = *A.vStart - A.aStart;                 // >0: ses görüntüden önce başlamış
#ifdef VD_TEST
        { char m[128]; snprintf(m, sizeof(m), "REC picture zero %.4f sound starts %.1f ms earlier", *A.vStart, off * 1000); TestLog(m); }
#endif
        if (off > -2 && off < 60) drop = (long long)(off * OUT_RATE + (off >= 0 ? 0.5 : -0.5));
    }
    F_go = TRUE;
    float *tmp = (float *)malloc(OUT_RATE * 2 * sizeof(float));
    if (!tmp) return 1;
    if (drop < 0) {   // ses geç başlamışsa başına sessizlik ekle
        long long z = -drop; memset(tmp, 0, OUT_RATE * 2 * sizeof(float));
        while (z > 0) { long long n = z > OUT_RATE ? OUT_RATE : z; if (!WriteFile(A.pipe, tmp, (DWORD)(n * 2 * sizeof(float)), &wr, NULL)) break; z -= n; }
        drop = 0;
    }
    for (;;) {
        size_t n = 0;
        EnterCriticalSection(&F_cs);
        if (drop > 0 && F_len) { size_t d = (size_t)drop < F_len ? (size_t)drop : F_len; memmove(F_buf, F_buf + d * 2, (F_len - d) * 2 * sizeof(float)); F_len -= d; drop -= d; }
        if (drop <= 0 && F_len) { n = F_len > OUT_RATE ? OUT_RATE : F_len; memcpy(tmp, F_buf, n * 2 * sizeof(float)); memmove(F_buf, F_buf + n * 2, (F_len - n) * 2 * sizeof(float)); F_len -= n; }
        LeaveCriticalSection(&F_cs);
        if (!n) { if (A.stop && drop <= 0) break; if (A.stop) break; Sleep(5); continue; }   // durdurulunca kalan sesi de yazıp çık
        if (!WriteFile(A.pipe, tmp, (DWORD)(n * 2 * sizeof(float)), &wr, NULL)) break;
    }
    free(tmp);
    return 0;
}
static DWORD WINAPI AudThread(LPVOID p) {
    (void)p;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    Src sys, mic;
    memset(&sys, 0, sizeof(sys)); memset(&mic, 0, sizeof(mic));
    if (A.sys) Reopen(&sys, TRUE, NULL);
    if (A.mic) Reopen(&mic, FALSE, A.micId);
    // Hiç ses aygıtı yoksa da kayıt sürer: ses izi sessiz başlar, aygıt takılınca aşağıdaki denetim ona bağlanır.
    if (!F_init) { InitializeCriticalSection(&F_cs); F_init = TRUE; }
    F_len = 0; F_go = FALSE;
    LARGE_INTEGER fq, t0, t; QueryPerformanceFrequency(&fq);
    long long written = 0;
    ULONGLONG nextCheck = GetTickCount64() + 250;
    const int LAT = OUT_RATE / 8;      // 125 ms gecikme tamponu: paketler düzensiz gelse de kesinti olmaz
    float *buf = (float *)malloc(sizeof(float) * OUT_RATE * 2);
    if (!buf) {
        CloseSrc(&sys); CloseSrc(&mic); CoUninitialize();
        A.stop = TRUE; SetEvent(A.started); return 1;
    }
    timeBeginPeriod(1);
    // kayıt başlangıcı: bu andan itibaren gelen ses tutulur, saat zamanı not edilir
    Discard(&sys); Discard(&mic);
    {
        FILETIME ft; GetSystemTimePreciseAsFileTime(&ft);
        ULONGLONG u = ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
        QueryPerformanceCounter(&t0);
        A.aStart = (double)(u - 116444736000000000ULL) / 1e7;
    }
    F_writer = CreateThread(NULL, 0, WriterThread, NULL, 0, NULL);
    if (!F_writer) A.stop = TRUE;
    SetEvent(A.started);
    while (!A.stop) {
        Sleep(10);
        Drain(&sys, t0.QuadPart, fq.QuadPart, written); Drain(&mic, t0.QuadPart, fq.QuadPart, written);
        if (GetTickCount64() >= nextCheck) {
            if (A.sys && (!sys.ring || sys.dead || DefaultMoved(&sys, eRender))) Reopen(&sys, TRUE, NULL);
            if (A.mic && (!mic.ring || mic.dead || (!A.micId[0] && DefaultMoved(&mic, eCapture)))) Reopen(&mic, FALSE, A.micId);
            nextCheck = GetTickCount64() + 250;
        }
        QueryPerformanceCounter(&t);
        long long span = (long long)((double)(t.QuadPart - t0.QuadPart) / fq.QuadPart * OUT_RATE) - written;
        long long due = span - LAT;
        if (due <= 0) continue;
        if (due > OUT_RATE) due = OUT_RATE;
        memset(buf, 0, sizeof(float) * due * 2);
        if (sys.ring) Take(&sys, buf, (int)due, A.sysGain);
        if (mic.ring) Take(&mic, buf, (int)due, A.micGain);
        for (long long i = 0; i < due * 2; i++) { if (buf[i] > 1) buf[i] = 1; else if (buf[i] < -1) buf[i] = -1; }
        FifoPush(buf, (int)due);
        written += due;
    }
    timeEndPeriod(1);
    free(buf);
    CloseSrc(&sys); CloseSrc(&mic);
    if (F_writer) {
        // kalan sesi yazması için kısa süre tanı, sonra yazıcıyı durdur
        for (int i = 0; i < 100; i++) { EnterCriticalSection(&F_cs); size_t l = F_len; LeaveCriticalSection(&F_cs); if (!l) break; Sleep(10); }
        if (WaitForSingleObject(F_writer, 1500) == WAIT_TIMEOUT) { CancelSynchronousIo(F_writer); WaitForSingleObject(F_writer, 1000); }
        CloseHandle(F_writer); F_writer = NULL;
    }
    CoUninitialize();
    return 0;
}
BOOL AudStart(BOOL sys, BOOL mic, const wchar_t *micId, HANDLE pipe, HANDLE ready, volatile double *vStart) {
    memset(&A, 0, sizeof(A));
    A.sys = sys; A.mic = mic; A.pipe = pipe; A.ready = ready; A.vStart = vStart;
    A.started = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!A.started) return FALSE;
    A.sysGain = 1.0f; A.micGain = 1.0f;
    if (micId) lstrcpynW(A.micId, micId, 256);
    A.thread = CreateThread(NULL, 0, AudThread, NULL, 0, NULL);
    if (A.thread && WaitForSingleObject(A.started, 6000) != WAIT_OBJECT_0) A.stop = TRUE;   // cihazlar açılıp yakalama başlayana kadar bekle
    if (!A.thread || A.stop) {
        if (A.ready) SetEvent(A.ready);
        if (A.thread) { WaitForSingleObject(A.thread, INFINITE); CloseHandle(A.thread); A.thread = NULL; }
        CloseHandle(A.started); A.started = NULL;
        return FALSE;
    }
    return TRUE;
}
void AudStop(void) {
    if (!A.thread) return;
    A.stop = TRUE;
    if (A.ready) SetEvent(A.ready);
    WaitForSingleObject(A.thread, 5000);
    CloseHandle(A.thread);
    if (A.started) { CloseHandle(A.started); A.started = NULL; }
    A.thread = NULL;
}
