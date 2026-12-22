// VideoDownloader - MLT motoru (Shotcut'un video motoru) program içinde.
// libmlt-7.dll, ilk kullanımda indirilen Shotcut klasöründen (pro.c) çalışma anında yüklenir; işlevler GetProcAddress ile alınır.
// Önizleme: "sdl2_audio" tüketicisi sesi çalar ve her kareyi "consumer-frame-show" olayıyla bize verir;
// kareyi RGBA olarak alıp editörün önizleme penceresine kendimiz çizeriz (StretchDIBits). Böylece ekran ile ses eşzamanlıdır.
#include "common.h"
#include <shlobj.h>

typedef void *mlt_repository, *mlt_profile, *mlt_producer, *mlt_consumer, *mlt_service, *mlt_properties, *mlt_frame, *mlt_event;
typedef struct { union { int i; void *p; } u; } mlt_event_data;
typedef void (*mlt_listener)(mlt_properties, void *, mlt_event_data);

static struct {
    mlt_repository (*factory_init)(const char *);
    int (*environment_set)(const char *, const char *);
    mlt_profile (*profile_init)(const char *);
    void (*profile_close)(mlt_profile);
    double (*profile_fps)(mlt_profile);
    mlt_producer (*factory_producer)(mlt_profile, const char *, const void *);
    mlt_consumer (*factory_consumer)(mlt_profile, const char *, const void *);
    mlt_service (*producer_service)(mlt_producer);
    mlt_properties (*producer_properties)(mlt_producer);
    mlt_properties (*consumer_properties)(mlt_consumer);
    int (*consumer_connect)(mlt_consumer, mlt_service);
    int (*consumer_start)(mlt_consumer);
    int (*consumer_stop)(mlt_consumer);
    int (*consumer_is_stopped)(mlt_consumer);
    void (*consumer_purge)(mlt_consumer);
    void (*consumer_close)(mlt_consumer);
    int (*producer_seek)(mlt_producer, int);
    int (*producer_set_speed)(mlt_producer, double);
    double (*producer_get_speed)(mlt_producer);
    int (*producer_position)(mlt_producer);
    int (*producer_get_length)(mlt_producer);
    void (*producer_close)(mlt_producer);
    int (*props_set)(mlt_properties, const char *, const char *);
    int (*props_set_int)(mlt_properties, const char *, int);
    int (*props_set_double)(mlt_properties, const char *, double);
    int (*props_get_int)(mlt_properties, const char *);
    mlt_event (*events_listen)(mlt_properties, void *, const char *, mlt_listener);
    mlt_frame (*event_data_to_frame)(mlt_event_data);
    int (*frame_get_image)(mlt_frame, uint8_t **, int *, int *, int *, int);
    int (*frame_get_position)(mlt_frame);
} X;

static HMODULE G_lib = NULL;
static int G_state = 0;               // 0 denenmedi, 1 hazır, -1 yüklenemedi
static mlt_profile G_prof = NULL;
static mlt_producer G_prod = NULL;
static mlt_consumer G_cons = NULL;
static HWND G_wnd = NULL;
static int G_pw = 640, G_ph = 360, G_len = 0;
static double G_fps = 30;
static CRITICAL_SECTION G_cs; static BOOL G_csInit = FALSE;
static BYTE *G_img = NULL; static int G_iw = 0, G_ih = 0, G_ipos = -1; static volatile LONG G_newFrame = 0;
static wchar_t G_root[MAX_PATH];
static wchar_t G_err[300];

const wchar_t *EngError(void) { return G_err; }
const wchar_t *EngRoot(void) { return G_root; }

static void ShortA(const wchar_t *p, char *out, int cap) {   // Türkçe karakterli yollar için kısa (8.3) yol
    wchar_t s[MAX_PATH]; DWORD n = GetShortPathNameW(p, s, MAX_PATH);
    char *u = ToUtf8(n && n < MAX_PATH ? s : p); lstrcpynA(out, u, cap); free(u);
}
static void PutEnv(const wchar_t *k, const wchar_t *v) {
    SetEnvironmentVariableW(k, v);
    wchar_t kv[MAX_PATH * 2]; wsprintfW(kv, L"%s=%s", k, v);
    _wputenv(kv);
    HMODULE u = GetModuleHandleW(L"ucrtbase.dll");
    if (u) { int (*pe)(const wchar_t *) = (int (*)(const wchar_t *))GetProcAddress(u, "_wputenv"); if (pe) pe(kv); }
}
#define LOADF(f, n) do { *(FARPROC *)&X.f = GetProcAddress(G_lib, n); if (!X.f) { wsprintfW(G_err, TR(L"Motor işlevi bulunamadı: %S"), n); return FALSE; } } while (0)
BOOL EngAvailable(void) { wchar_t exe[MAX_PATH]; return ProInstalled(exe); }
BOOL EngInit(void) {
    if (G_state) return G_state > 0;
    G_state = -1;
    if (!G_csInit) { InitializeCriticalSection(&G_cs); G_csInit = TRUE; }
    wchar_t exe[MAX_PATH];
    if (!ProInstalled(exe)) { G_state = 0; lstrcpyW(G_err, TR(L"Motor kurulu değil.")); return FALSE; }
    lstrcpyW(G_root, exe); wchar_t *s = wcsrchr(G_root, L'\\'); if (s) *s = 0;
    wchar_t p[MAX_PATH * 2], path[32768];
    // bağımlı DLL'ler motor klasöründe
    SetDllDirectoryW(G_root); AddDllDirectory(G_root);
    DWORD n = GetEnvironmentVariableW(L"PATH", path, 32768);
    wsprintfW(p, L"%s;", G_root);
    if (n && n < 30000) { wchar_t *np = (wchar_t *)malloc(sizeof(wchar_t) * 33000); if (!np) return FALSE; wcscpy(np, p); wcscat(np, path); SetEnvironmentVariableW(L"PATH", np); free(np); }
    wchar_t q[MAX_PATH];
    PathJoin(q, G_root, L"share\\mlt"); PutEnv(L"MLT_DATA", q);
    PathJoin(q, G_root, L"lib\\mlt"); PutEnv(L"MLT_REPOSITORY", q);
    PathJoin(q, G_root, L"lib\\qt6"); PutEnv(L"QT_PLUGIN_PATH", q);
    PathJoin(q, G_root, L"lib\\frei0r-1"); PutEnv(L"FREI0R_PATH", q);
    PathJoin(q, G_root, L"lib\\ladspa"); PutEnv(L"LADSPA_PATH", q);
    PutEnv(L"SDL_AUDIODRIVER", L"directsound");
    PathJoin(p, G_root, L"libmlt-7.dll");
    G_lib = LoadLibraryExW(p, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    DWORD le = GetLastError();
    HataYenidenKur();
    if (!G_lib) { wsprintfW(G_err, TR(L"Motor yüklenemedi (hata %lu)."), le); SacKontrol(le, 0); return FALSE; }
    LOADF(factory_init, "mlt_factory_init"); LOADF(environment_set, "mlt_environment_set");
    LOADF(profile_init, "mlt_profile_init"); LOADF(profile_close, "mlt_profile_close"); LOADF(profile_fps, "mlt_profile_fps");
    LOADF(factory_producer, "mlt_factory_producer"); LOADF(factory_consumer, "mlt_factory_consumer");
    LOADF(producer_service, "mlt_producer_service"); LOADF(producer_properties, "mlt_producer_properties"); LOADF(consumer_properties, "mlt_consumer_properties");
    LOADF(consumer_connect, "mlt_consumer_connect"); LOADF(consumer_start, "mlt_consumer_start"); LOADF(consumer_stop, "mlt_consumer_stop");
    LOADF(consumer_is_stopped, "mlt_consumer_is_stopped"); LOADF(consumer_purge, "mlt_consumer_purge"); LOADF(consumer_close, "mlt_consumer_close");
    LOADF(producer_seek, "mlt_producer_seek"); LOADF(producer_set_speed, "mlt_producer_set_speed"); LOADF(producer_get_speed, "mlt_producer_get_speed");
    LOADF(producer_position, "mlt_producer_position"); LOADF(producer_get_length, "mlt_producer_get_length"); LOADF(producer_close, "mlt_producer_close");
    LOADF(props_set, "mlt_properties_set"); LOADF(props_set_int, "mlt_properties_set_int"); LOADF(props_set_double, "mlt_properties_set_double"); LOADF(props_get_int, "mlt_properties_get_int");
    LOADF(events_listen, "mlt_events_listen"); LOADF(event_data_to_frame, "mlt_event_data_to_frame");
    LOADF(frame_get_image, "mlt_frame_get_image"); LOADF(frame_get_position, "mlt_frame_get_position");
    char repo[MAX_PATH * 2], data[MAX_PATH * 2];
    PathJoin(q, G_root, L"lib\\mlt"); ShortA(q, repo, sizeof repo);
    PathJoin(q, G_root, L"share\\mlt"); ShortA(q, data, sizeof data);
    if (!X.factory_init(repo)) { lstrcpyW(G_err, TR(L"Motor başlatılamadı.")); return FALSE; }
    HataYenidenKur();
    X.environment_set("MLT_DATA", data);
    G_state = 1;
    return TRUE;
}
// her kare gösterilirken (tüketici iş parçacığında)
static void OnFrameShow(mlt_properties owner, void *data, mlt_event_data ev) {
    (void)owner; (void)data;
    mlt_frame fr = X.event_data_to_frame(ev);
    if (!fr) return;
    uint8_t *img = NULL; int fmt = 2 /* rgba */, w = G_pw, h = G_ph;
    if (X.frame_get_image(fr, &img, &fmt, &w, &h, 0) || !img || fmt != 2 || w <= 0 || h <= 0 || (size_t)w > SIZE_MAX / 4 / (size_t)h) return;
    EnterCriticalSection(&G_cs);
    if (!G_img || w != G_iw || h != G_ih) { free(G_img); G_img = (BYTE *)malloc((size_t)w * h * 4); G_iw = w; G_ih = h; }
    if (G_img) {
        // RGBA -> BGRA (GDI)
        const uint8_t *s = img; BYTE *d = G_img; size_t n = (size_t)w * h;
        for (size_t i = 0; i < n; i++, s += 4, d += 4) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255; }
    }
    G_ipos = X.frame_get_position(fr);
    LeaveCriticalSection(&G_cs);
    if (!InterlockedExchange(&G_newFrame, 1)) PostMessageW(G_wnd, WM_ENG_FRAME, 0, 0);
}
void EngClose(void) {
    if (G_state <= 0) return;
    if (G_cons) { X.consumer_stop(G_cons); X.consumer_close(G_cons); G_cons = NULL; }
    if (G_prod) { X.producer_close(G_prod); G_prod = NULL; }
    if (G_prof) { X.profile_close(G_prof); G_prof = NULL; }
    G_len = 0;
}
// mltFile: WriteMltFull ile yazılmış proje; wnd: kare geldiğinde WM_ENG_FRAME alacak pencere; pw/ph: önizleme boyutu
BOOL EngLoad(const wchar_t *mltFile, HWND wnd, int pw, int ph, int startFrame) {
    if (!EngInit()) return FALSE;
    EngClose();
    G_wnd = wnd; G_pw = pw & ~1; G_ph = ph & ~1;
    char f[MAX_PATH * 2]; ShortA(mltFile, f, sizeof f);
    G_prof = X.profile_init(NULL);
    if (!G_prof) return FALSE;
    G_prod = X.factory_producer(G_prof, "xml", f);
    if (!G_prod) { lstrcpyW(G_err, TR(L"Proje motorda açılamadı.")); X.profile_close(G_prof); G_prof = NULL; return FALSE; }
    G_fps = X.profile_fps(G_prof); if (G_fps < 1) G_fps = 30;
    G_len = X.producer_get_length(G_prod);
    G_cons = X.factory_consumer(G_prof, "sdl2_audio", NULL);
    if (!G_cons) { lstrcpyW(G_err, TR(L"Ses çıkışı açılamadı.")); EngClose(); return FALSE; }
    mlt_properties cp = X.consumer_properties(G_cons);
    X.props_set_int(cp, "width", G_pw); X.props_set_int(cp, "height", G_ph);
    X.props_set(cp, "mlt_image_format", "rgba");
    X.props_set_int(cp, "real_time", 2);
    X.props_set_int(cp, "terminate_on_pause", 0);
    X.props_set(cp, "rescale", "bilinear");
    X.props_set_int(cp, "progressive", 1);
    X.props_set_int(cp, "frequency", 48000); X.props_set_int(cp, "channels", 2);
    X.props_set_int(cp, "buffer", 1);
    X.events_listen(cp, NULL, "consumer-frame-show", OnFrameShow);
    X.producer_set_speed(G_prod, 0);
    if (startFrame > 0) X.producer_seek(G_prod, startFrame);
    X.consumer_connect(G_cons, X.producer_service(G_prod));
    if (X.consumer_start(G_cons)) { lstrcpyW(G_err, TR(L"Önizleme başlatılamadı.")); EngClose(); return FALSE; }
    return TRUE;
}
BOOL EngLoaded(void) { return G_prod != NULL; }
double EngFps(void) { return G_fps; }
int EngLength(void) { return G_len; }
void EngSeek(double sec) {
    if (!G_prod) return;
    int fr = (int)floor(sec * G_fps + 0.5); if (fr < 0) fr = 0; if (G_len > 0 && fr > G_len - 1) fr = G_len - 1;
    X.producer_seek(G_prod, fr);
    if (G_cons) { X.consumer_purge(G_cons); X.props_set_int(X.consumer_properties(G_cons), "refresh", 1); }
}
void EngPlay(BOOL play) {
    if (!G_prod) return;
    X.producer_set_speed(G_prod, play ? 1.0 : 0.0);
    if (G_cons) { if (!play) X.consumer_purge(G_cons); X.props_set_int(X.consumer_properties(G_cons), "refresh", 1); }
}
double EngPos(void) { return G_prod ? X.producer_position(G_prod) / G_fps : 0; }
void EngVolume(double v) { if (G_cons) X.props_set_double(X.consumer_properties(G_cons), "volume", v); }
// son kareyi pencereye çiz (WM_ENG_FRAME / WM_PAINT)
void EngPaint(HDC dc, RECT *r) {
    InterlockedExchange(&G_newFrame, 0);
    if (!G_csInit) return;
    EnterCriticalSection(&G_cs);
    if (G_img && G_iw > 0) {
        BITMAPINFO bi = { 0 }; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = G_iw; bi.bmiHeader.biHeight = -G_ih;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        int rw = r->right - r->left, rh = r->bottom - r->top;
        SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, NULL);
        StretchDIBits(dc, r->left, r->top, rw, rh, 0, 0, G_iw, G_ih, G_img, &bi, DIB_RGB_COLORS, SRCCOPY);
    } else FillRect(dc, r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    LeaveCriticalSection(&G_cs);
}
int EngShownFrame(void) { return G_ipos; }
// önizlemedeki kareyi PNG olarak kaydet (tam proje çözünürlüğü yerine önizleme boyutunda)
BOOL EngSaveFrame(const wchar_t *png) {
    if (!G_csInit || !G_img) return FALSE;
    wchar_t tmp[MAX_PATH], raw[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); PathJoin(raw, tmp, L"VideoDownloader_kare.raw");
    int w, h;
    EnterCriticalSection(&G_cs);
    w = G_iw; h = G_ih;
    HANDLE f = CreateFileW(raw, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) { DWORD wr; WriteFile(f, G_img, (DWORD)w * h * 4, &wr, NULL); CloseHandle(f); }
    LeaveCriticalSection(&G_cs);
    wchar_t cmd[MAX_PATH * 3 + 200];
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -y -f rawvideo -pix_fmt bgra -s %dx%d -i \"%s\" -frames:v 1 \"%s\"", g_tools, w, h, raw, png);
    int rc = RunHidden(cmd, g_tools, 20000);
    DeleteFileW(raw);
    return rc == 0;
}
