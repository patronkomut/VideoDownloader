#ifdef VD_TEST
#define PLAYER_CLS L"VDPlayerTest"
#else
#define PLAYER_CLS L"VDPlayer"
#endif
// VideoDownloader - oynatıcı penceresi (libmpv gömülü, kendi kontrollerimiz)
#include "common.h"
#include "ui.h"
#include <dxgi.h>
#include <commdlg.h>

#define MPVFN(name) static __typeof__(name) *p_##name
MPVFN(mpv_create); MPVFN(mpv_initialize); MPVFN(mpv_set_option_string); MPVFN(mpv_command);
MPVFN(mpv_set_property_string); MPVFN(mpv_observe_property); MPVFN(mpv_wait_event);
MPVFN(mpv_set_wakeup_callback); MPVFN(mpv_terminate_destroy); MPVFN(mpv_error_string);
MPVFN(mpv_hook_add); MPVFN(mpv_hook_continue); MPVFN(mpv_get_property); MPVFN(mpv_free);

static BOOL LoadMpv(void) {
    static HMODULE h = NULL;
    if (h) return TRUE;
    wchar_t dll[MAX_PATH];
    PathJoin(dll, g_tools, L"libmpv-2.dll");
    SetDllDirectoryW(g_tools); AddDllDirectory(g_tools);
    h = LoadLibraryExW(dll, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    DWORD le = GetLastError();
    HataYenidenKur();
    if (!h) { SacKontrol(le, 0); return FALSE; }
#define GETFN(name) p_##name = (__typeof__(name) *)(void *)GetProcAddress(h, #name); if (!p_##name) { FreeLibrary(h); h = NULL; return FALSE; }
    GETFN(mpv_create); GETFN(mpv_initialize); GETFN(mpv_set_option_string); GETFN(mpv_command);
    GETFN(mpv_set_property_string); GETFN(mpv_observe_property); GETFN(mpv_wait_event);
    GETFN(mpv_set_wakeup_callback); GETFN(mpv_terminate_destroy); GETFN(mpv_error_string);
    p_mpv_hook_add = (__typeof__(mpv_hook_add) *)(void *)GetProcAddress(h, "mpv_hook_add");
    p_mpv_hook_continue = (__typeof__(mpv_hook_continue) *)(void *)GetProcAddress(h, "mpv_hook_continue");
    p_mpv_get_property = (__typeof__(mpv_get_property) *)(void *)GetProcAddress(h, "mpv_get_property");
    p_mpv_free = (__typeof__(mpv_free) *)(void *)GetProcAddress(h, "mpv_free");
    return TRUE;
}

enum { PB_PREV = 300, PB_BACK, PB_PLAY, PB_FWD, PB_NEXT, PB_SPDOWN, PB_SPUP,
       PB_SP025, PB_SP05, PB_SP1, PB_SP15, PB_SP2, PB_SP3, PB_SP4,
       PB_LOOP, PB_MUTE, PB_LIST, PB_FS, PB_SUB, PB_AI, PB_EDIT, PB_LB, PB_VOLEDIT };
static const double SP_PRESET[7] = { 0.25, 0.5, 1, 1.5, 2, 3, 4 };
static const wchar_t *SP_LABEL[7] = { L"0.25x", L"0.5x", L"1x", L"1.5x", L"2x", L"3x", L"4x" };

static struct {
    HWND wnd, video, lb, edit;
    HWND btn[PB_AI - PB_PREV + 1];
    HWND voledit;
    int subOn;
    int compact; int ai, vw, vh; double aiScale;   // yapay zeka ile netleştirme (RTX Video Super Resolution)
    mpv_handle *mpv;
    double pos, dur, vol, speed;
    int paused, muted, plpos, loop, showList, fs, dragSeek, dragVol;
    PItem *items; int n;
    wchar_t title[MAX_PATH];
    RECT seekR, volR;
    WINDOWPLACEMENT wp; LONG_PTR style;
    HWND bar;                 // alt kontrol paneli (ayrı pencere: tam ekranda videonun üstünde durur)
    int barHidden;            // fare hareketsizken gizlenir
    DWORD lastMove; POINT lastPt;
    wchar_t lastList[MAX_PATH];
} P;
static BOOL g_playerProc = FALSE;   // oynatıcı kendi sürecinde mi çalışıyor
#define BAR_H S(150)

static void MpvCmd(const char *a0, const char *a1, const char *a2, const char *a3) {
    if (!P.mpv) return;
    const char *args[5] = { a0, a1, a2, a3, NULL };
    p_mpv_command(P.mpv, args);
}
static void MpvSet(const char *prop, const char *val) { if (P.mpv) p_mpv_set_property_string(P.mpv, prop, val); }
static void MpvSetD(const char *prop, double v) { char b[64]; snprintf(b, sizeof(b), "%.4f", v); MpvSet(prop, b); }

static int PListW(void) { return (P.showList && P.n > 1 && !P.fs) ? S(300) : 0; }

// sağdaki düğmelerin yazıları: dar pencerede yalnızca simge (düğmeler sol taraftakilerin üstüne binmesin)
static void BtnLabels(void) {
    static const wchar_t *L3[3] = { L"\uE8EE  Döngü: Kapalı", L"\uE8ED  Döngü: Bu video", L"\uE8EE  Döngü: Tüm liste" };
    static const wchar_t *S3[3] = { L"\uE8EE", L"\uE8ED", L"\uE8EE  Tümü" };
    BOOL c = P.compact;
    SetWindowTextW(P.btn[PB_LOOP - PB_PREV], c ? TR(S3[P.loop]) : TR(L3[P.loop]));
    SetWindowTextW(P.btn[PB_FS - PB_PREV], P.fs ? (c ? L"\uE73F" : TR(L"\uE73F  Pencere")) : (c ? L"\uE740" : TR(L"\uE740  Tam ekran")));
    SetWindowTextW(P.btn[PB_LIST - PB_PREV], c ? L"\uE8FD" : TR(L"\uE8FD  Liste"));
    SetWindowTextW(P.btn[PB_SUB - PB_PREV], c ? L"\uE7F0" : (P.subOn ? TR(L"\uE7F0  Altyazı açık") : TR(L"\uE7F0  Altyazı")));
    SetWindowTextW(P.btn[PB_AI - PB_PREV], c ? TR(L"\uE9F5  RTX") : TR(L"\uE9F5  Netleştir (RTX)"));
}
static void PlayerLayout(void) {
    RECT cr; GetClientRect(P.wnd, &cr);
    int w = cr.right, h = cr.bottom, lw = PListW();
    int vw = w - lw; if (vw < 10) vw = 10;
    BOOL showBar = !P.barHidden;
    // tam ekranda video bütün ekranı kaplar, panel üstüne biner; pencerede panel videonun altındadır
    int vh = (P.fs || !showBar) ? h : h - BAR_H; if (vh < 10) vh = 10;
    MoveWindow(P.video, 0, 0, vw, vh, TRUE);
    ShowWindow(P.lb, lw ? SW_SHOW : SW_HIDE);
    if (lw) MoveWindow(P.lb, w - lw, S(34), lw, h - S(34), TRUE);
    if (showBar) { SetWindowPos(P.bar, HWND_TOP, 0, h - BAR_H, vw, BAR_H, SWP_SHOWWINDOW | SWP_NOACTIVATE); }
    else ShowWindow(P.bar, SW_HIDE);
    w = vw;
    int y0 = 0;
    P.seekR.left = S(16); P.seekR.right = w - S(200); P.seekR.top = y0 + S(30); P.seekR.bottom = y0 + S(46);
    int y1 = y0 + S(54), x = S(16);
    struct { int id, w; } row1[] = { { PB_PREV, 54 }, { PB_BACK, 64 }, { PB_PLAY, 90 }, { PB_FWD, 64 }, { PB_NEXT, 54 } };
    for (int i = 0; i < 5; i++) { MoveWindow(P.btn[row1[i].id - PB_PREV], x, y1, S(row1[i].w), S(38), TRUE); x += S(row1[i].w + 6); }
    // sağ taraf: döngü, liste, tam ekran
    int xr = w - S(16);
    int cmp = (w - S(16) - S(132 + 92 + 176 + 116 + 176)) < x + S(14);
    if (cmp != P.compact) { P.compact = cmp; BtnLabels(); }
    static const int WF[5] = { 132, 86, 170, 110, 170 }, WC[5] = { 46, 46, 46, 46, 84 };
    const int *bw = cmp ? WC : WF; int gap = cmp ? 4 : 6;
    static const int ids[5] = { PB_FS, PB_LIST, PB_LOOP, PB_SUB, PB_AI };
    for (int i = 0; i < 5; i++) {
        xr -= S(bw[i]) + (i ? S(gap) : 0);
        BOOL fit = xr >= x + S(4);
        ShowWindow(P.btn[ids[i] - PB_PREV], fit ? SW_SHOWNA : SW_HIDE);
        MoveWindow(P.btn[ids[i] - PB_PREV], xr, y1, S(bw[i]), S(38), TRUE);
    }
    if (P.ai) PostMessageW(P.wnd, WM_APP + 77, 0, 0);   // pencere boyutu değişti: büyütme oranını yenile
    // 2. satır: hız + ses
    int y2 = y0 + S(102); x = S(16) + S(44);
    MoveWindow(P.btn[PB_SPDOWN - PB_PREV], x, y2, S(38), S(36), TRUE); x += S(42);
    MoveWindow(P.edit, x, y2 + S(6), S(62), S(24), TRUE); x += S(70);
    MoveWindow(P.btn[PB_SPUP - PB_PREV], x, y2, S(38), S(36), TRUE); x += S(50);
    for (int i = 0; i < 7; i++) { int bw = i < 2 ? 58 : (i == 3 ? 52 : 44); MoveWindow(P.btn[PB_SP025 - PB_PREV + i], x, y2, S(bw), S(36), TRUE); x += S(bw + 5); }
    x += S(20);
    MoveWindow(P.btn[PB_MUTE - PB_PREV], x, y2, S(84), S(36), TRUE); x += S(94);
    P.volR.left = x; P.volR.right = x + S(150); P.volR.top = y2 + S(12); P.volR.bottom = y2 + S(24);
    MoveWindow(P.voledit, P.volR.right + S(14), y2 + S(6), S(52), S(24), TRUE);
    InvalidateRect(P.wnd, NULL, FALSE);
    InvalidateRect(P.bar, NULL, FALSE);
}
// paneli göster / gizle (fare hareket edince görünür, oynarken 2,5 sn hareketsiz kalınca kaybolur)
static void ShowBar(BOOL show) {
    if (!P.bar || show == !P.barHidden) return;
    P.barHidden = !show;
    PlayerLayout();
}
static void NoteActivity(void) { P.lastMove = GetTickCount(); if (P.barHidden) ShowBar(TRUE); }
static void SpeedText(double v, wchar_t *out) {
    char b[32]; snprintf(b, sizeof(b), "%.2f", v);
    char *e = b + strlen(b) - 1; while (e > b && *e == '0') *e-- = 0; if (*e == '.') *e = 0;
    MultiByteToWideChar(CP_UTF8, 0, b, -1, out, 32);
}
static void UpdateSpeedEdit(void) {
    if (GetFocus() == P.edit) return;
    wchar_t t[32]; SpeedText(P.speed, t); SetWindowTextW(P.edit, t);
}
static void UpdateVolEdit(void) {
    if (GetFocus() == P.voledit) return;
    wchar_t t[16]; wsprintfW(t, L"%d", (int)(P.vol + 0.5)); SetWindowTextW(P.voledit, t);
}
static void InvalBar(void) { if (P.bar && !P.barHidden) InvalidateRect(P.bar, NULL, FALSE); }
static void SyncBtnStates(void);
static void InvalBtns(void) { SyncBtnStates(); for (int i = 0; i <= PB_AI - PB_PREV; i++) InvalidateRect(P.btn[i], NULL, FALSE); }

static void MainPaint(void) {
    PAINTSTRUCT ps; HDC dc = BeginPaint(P.wnd, &ps);
    RECT cr; GetClientRect(P.wnd, &cr);
    int w = cr.right, lw = PListW();
    FillRect(dc, &cr, g_brPanel);
    if (lw) {
        RECT hr = { w - lw, 0, w, S(34) };
        SetBkMode(dc, TRANSPARENT); SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY);
        wchar_t t[160]; wsprintfW(t, TR(L"  Oynatma listesi · %d video"), P.n);
        DrawTextW(dc, t, -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    EndPaint(P.wnd, &ps);
}
static void PlayerPaint(void) {
    PAINTSTRUCT ps;
    HDC dc0 = BeginPaint(P.bar, &ps);
    RECT cr; GetClientRect(P.bar, &cr);
    int w = cr.right, h = cr.bottom;
    // çift tamponlu çizim (titreme olmasın)
    HDC dc = CreateCompatibleDC(dc0);
    HBITMAP bm = CreateCompatibleBitmap(dc0, w, h);
    HGDIOBJ obm = SelectObject(dc, bm);
    FillRect(dc, &cr, g_brPanel);
    SetBkMode(dc, TRANSPARENT);
    int y0 = 0;
    // başlık
    wchar_t ttl[MAX_PATH + 32];
    if (P.plpos >= 0 && P.plpos < P.n) {
        if (P.n > 1) wsprintfW(ttl, L"%d/%d   %s", P.plpos + 1, P.n, P.items[P.plpos].name);
        else lstrcpynW(ttl, P.items[P.plpos].name, MAX_PATH);
    } else ttl[0] = 0;
    RECT tr = { S(16), y0 + S(6), w - S(16), y0 + S(26) };
    SelectObject(dc, g_fNorm); SetTextColor(dc, C_WHITE);
    DrawTextW(dc, ttl, -1, &tr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    // sarma çubuğu
    RECT sb = P.seekR; sb.top += S(5); sb.bottom -= S(5);
    FillRound(dc, &sb, C_PANEL2, S(6));
    double frac = (P.dur > 0) ? P.pos / P.dur : 0; if (frac < 0) frac = 0; if (frac > 1) frac = 1;
    RECT fill = sb; fill.right = sb.left + (int)((sb.right - sb.left) * frac);
    if (fill.right - fill.left > S(4)) FillRound(dc, &fill, C_GREEN, S(6));
    int kx = fill.right, ky = (P.seekR.top + P.seekR.bottom) / 2, kr = S(7);
    HBRUSH wb = CreateSolidBrush(C_WHITE); HPEN np = CreatePen(PS_SOLID, 1, C_WHITE);
    HGDIOBJ ob = SelectObject(dc, wb), op = SelectObject(dc, np);
    Ellipse(dc, kx - kr, ky - kr, kx + kr, ky + kr);
    SelectObject(dc, ob); SelectObject(dc, op);
    // zaman
    wchar_t a[32], b[32], t[128];
    FmtTime(P.pos, a); FmtTime(P.dur, b);
    if (fabs(P.speed - 1) > 1e-3 && P.dur > 0 && P.speed > 0) {
        wchar_t c[32]; FmtTime((P.dur - P.pos) / P.speed, c);
        wsprintfW(t, TR(L"%s / %s   (%s kaldı)"), a, b, c);
    } else wsprintfW(t, L"%s / %s", a, b);
    RECT tm = { w - S(190), P.seekR.top - S(4), w - S(12), P.seekR.bottom + S(4) };
    SelectObject(dc, g_fSmall); SetTextColor(dc, C_WHITE);
    DrawTextW(dc, t, -1, &tm, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    // HIZ etiketi
    int y2 = y0 + S(102);
    RECT hz = { S(16), y2, S(60), y2 + S(36) };
    SelectObject(dc, g_fNorm); SetTextColor(dc, C_GRAY);
    DrawTextW(dc, TR(L"Hız"), -1, &hz, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    // ses kaydırıcısı
    RECT vb = P.volR;
    FillRound(dc, &vb, C_PANEL2, S(6));
    double vf = P.vol / 150.0; if (vf < 0) vf = 0; if (vf > 1) vf = 1;
    RECT vfill = vb; vfill.right = vb.left + (int)((vb.right - vb.left) * vf);
    if (vfill.right - vfill.left > S(4)) FillRound(dc, &vfill, P.muted ? C_GRAY : C_GREEN, S(6));
    // %100 işareti
    int x100 = vb.left + (vb.right - vb.left) * 100 / 150;
    RECT mk = { x100, vb.top - S(4), x100 + 1, vb.bottom + S(4) }; FillRect(dc, &mk, g_brWhite);
    ob = SelectObject(dc, wb); op = SelectObject(dc, np);
    Ellipse(dc, vfill.right - kr, (vb.top + vb.bottom) / 2 - kr, vfill.right + kr, (vb.top + vb.bottom) / 2 + kr);
    SelectObject(dc, ob); SelectObject(dc, op);
    DeleteObject(wb); DeleteObject(np);
    RECT vr = { vb.right + S(70), y2, vb.right + S(90), y2 + S(36) };
    SetTextColor(dc, C_WHITE); SelectObject(dc, g_fNorm);
    DrawTextW(dc, L"%", -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    // ipucu
    RECT hint = { vr.right + S(10), y2, w - S(16), y2 + S(36) };
    SetTextColor(dc, C_GRAY); SelectObject(dc, g_fTiny);
    DrawTextW(dc, TR(L"Boşluk: duraklat · ← →: 10 sn · ↑ ↓: ses · [ ]: hız · F: tam ekran · R: döngü · V: altyazı · Backspace: 1x"),
              -1, &hint, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    BitBlt(dc0, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obm); DeleteObject(bm); DeleteDC(dc);
    EndPaint(P.bar, &ps);
}

static void SetSpeed(double v) {
    if (!(v > 0)) return;
    if (v < 0.05) v = 0.05; if (v > 16) v = 16;
    v = floor(v * 100 + 0.5) / 100;
    MpvSetD("speed", v);
    char msg[64]; snprintf(msg, sizeof(msg), "Hız: %.2fx", v);
    MpvCmd("show-text", msg, "800", NULL);
}
static void StepSpeed(int dir) {
    double st = (P.speed < 1 - 1e-6 || (fabs(P.speed - 1) < 1e-6 && dir < 0)) ? 0.05 : 0.25;
    SetSpeed(floor((P.speed + dir * st) / st + 0.5) * st);
}
static void SetLoop(int m) {
    P.loop = m % 3;
    MpvSet("loop-file", P.loop == 1 ? "inf" : "no");
    MpvSet("loop-playlist", P.loop == 2 ? "inf" : "no");
    BtnLabels();
    static const char *M3[3] = { "Döngü kapalı", "Döngü: bu video", "Döngü: tüm liste" };
    MpvCmd("show-text", M3[P.loop], "900", NULL);
    InvalBtns();
}
static void SetVol(double v) { if (v < 0) v = 0; if (v > 150) v = 150; MpvSetD("volume", v); if (P.muted) MpvSet("mute", "no"); }
static void SeekBy(double s) { char b[32]; snprintf(b, sizeof(b), "%.1f", s); MpvCmd("seek", b, "relative", NULL); }
static void SeekAbs(double t, BOOL exact) { char b[32]; snprintf(b, sizeof(b), "%.3f", t); MpvCmd("seek", b, exact ? "absolute+exact" : "absolute+keyframes", NULL); }
static void GoTo(int i) { if (i < 0 || i >= P.n) return; char b[16]; snprintf(b, sizeof(b), "%d", i); MpvSet("playlist-pos", b); }

// ---------- yapay zeka ile netleştirme (NVIDIA RTX Video Super Resolution / Intel VSR) ----------
// mpv'nin d3d11vpp süzgeci ekran kartının video işlemcisiyle büyütür; NVIDIA'da RTX VSR kullanılır.
// Optimus dizüstülerde görüntü normalde Intel kartta işlenir; netleştirme açıkken NVIDIA kart seçilir.
static int HasNvidia(void) {
    static int r = -1;
    if (r >= 0) return r;
    r = 0;
    HMODULE d = LoadLibraryW(L"dxgi.dll"); if (!d) return r;
    typedef HRESULT (WINAPI *CF)(REFIID, void **);
    CF cf = (CF)(void *)GetProcAddress(d, "CreateDXGIFactory1"); if (!cf) { FreeLibrary(d); return r; }
    static const GUID IID_F1 = { 0x770aae78, 0xf26f, 0x4dba, { 0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87 } };
    IDXGIFactory1 *f = NULL;
    if (FAILED(cf(&IID_F1, (void **)&f)) || !f) { FreeLibrary(d); return r; }
    IDXGIAdapter1 *a = NULL;
    for (UINT i = 0; SUCCEEDED(f->lpVtbl->EnumAdapters1(f, i, &a)) && a; i++) {
        DXGI_ADAPTER_DESC1 ds; if (SUCCEEDED(a->lpVtbl->GetDesc1(a, &ds)) && ds.VendorId == 0x10DE) r = 1;
        a->lpVtbl->Release(a);
    }
    f->lpVtbl->Release(f);
    FreeLibrary(d);
    return r;
}
static void AIOptions(BOOL init) {
    // init: mpv_initialize öncesi seçenekler; sonrası: özellik olarak
    const char *k[3] = { "hwdec", "gpu-api", "d3d11-adapter" };
    const char *v[3] = { P.ai ? "d3d11va" : "auto-safe", P.ai ? "d3d11" : "auto", P.ai && HasNvidia() ? "NVIDIA" : "" };
    for (int i = 0; i < 3; i++) { if (init) p_mpv_set_option_string(P.mpv, k[i], v[i]); else MpvSet(k[i], v[i]); }
}
static void ApplyAIScale(BOOL force) {
    if (!P.mpv) return;
    if (!P.ai || P.vw <= 0 || P.vh <= 0) { if (P.aiScale != 0 || force) { MpvSet("vf", ""); P.aiScale = 0; } return; }
    RECT r; GetClientRect(P.video, &r);
    double sx = (double)r.right / P.vw, sy = (double)r.bottom / P.vh, sc = sx < sy ? sx : sy;
    // Video Super Resolution yalnızca büyütürken çalışır. Video pencereden büyük/eşitse (ör. 1080p video, 1080p ekran)
    // en az 4K'ya (kısa kenar 2160) büyütülür, ardından pencereye küçültülür: bloklar temizlenir, ayrıntı keskinleşir.
    if (HasNvidia()) { int sh = P.vw < P.vh ? P.vw : P.vh; if (sh > 0 && sh <= 1440) { double t = 2160.0 / sh; if (sc < t) sc = t; } }
    if (sc < 1.0) sc = 1.0;
    if (sc > 4) sc = 4;
    if (!force && P.aiScale > 0 && fabs(sc - P.aiScale) / P.aiScale < 0.08) return;
    P.aiScale = sc;
    char vf[160]; snprintf(vf, sizeof vf, "d3d11vpp=scale=%.3f:scaling-mode=%s", sc, HasNvidia() ? "nvidia" : "intel");
    MpvSet("vf", vf);
}
static void SetAI(int on, BOOL user) {
    if (on == P.ai) { ApplyAIScale(TRUE); return; }
    P.ai = on; SaveSettingInt(L"OynaticiNetlestir", on);
    AIOptions(FALSE);
    MpvSet("vo", "gpu-next");   // ekran kartı seçimi değişti: görüntü çıkışını yeniden başlat
    P.aiScale = 0; ApplyAIScale(TRUE);
    InvalBtns();
    if (user) {
        wchar_t w[300]; int sh = P.vw < P.vh ? P.vw : P.vh;
        if (on && HasNvidia() && sh > 0) _snwprintf(w, 299, TR(L"Yapay zeka ile netleştirme açık (NVIDIA RTX): %dp → %dp"), sh, (int)(sh * (P.aiScale > 0 ? P.aiScale : 1) + 0.5));
        else lstrcpynW(w, on ? (HasNvidia() ? TR(L"Yapay zeka ile netleştirme açık (NVIDIA RTX)") : TR(L"Netleştirme açık (ekran kartı)")) : TR(L"Netleştirme kapalı"), 300);
        w[299] = 0;
        char *m = ToUtf8(w); if (m) { MpvCmd("show-text", m, "2000", NULL); free(m); }
    }
}
static void ToggleFs(void) {
    if (!P.fs) {
        P.wp.length = sizeof(P.wp); GetWindowPlacement(P.wnd, &P.wp);
        P.style = GetWindowLongPtrW(P.wnd, GWL_STYLE);
        MONITORINFO mi = { sizeof(mi) };
        GetMonitorInfoW(MonitorFromWindow(P.wnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongPtrW(P.wnd, GWL_STYLE, (P.style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        P.fs = 1;
        SetWindowPos(P.wnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        P.fs = 0;
        SetWindowLongPtrW(P.wnd, GWL_STYLE, P.style);
        SetWindowPlacement(P.wnd, &P.wp);
        SetWindowPos(P.wnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    BtnLabels();
    P.lastMove = GetTickCount();
    PlayerLayout();
}
// ---------- altyazılar ----------
// Düğme bir menü açar: videodaki altyazılar, kapat, dosyadan yükle, kaynaktan indir. Altyazı yoksa ya da
// yüklenemezse kullanıcıya nedeni söylenir (eskiden "cycle sub" hiçbir şey olmadan geçiyordu).
static char *MpvStr(const char *prop) {
    char *v = NULL;
    if (P.mpv && p_mpv_get_property && p_mpv_free && p_mpv_get_property(P.mpv, prop, MPV_FORMAT_STRING, &v) >= 0) return v;
    return NULL;
}
static int64_t MpvInt(const char *prop, int64_t def) { int64_t v = def; if (!P.mpv || !p_mpv_get_property || p_mpv_get_property(P.mpv, prop, MPV_FORMAT_INT64, &v) < 0) return def; return v; }
typedef struct { int id, sel, ext; wchar_t label[200]; } SubTrack;
static int SubTracks(SubTrack *t, int cap) {
    int n = (int)MpvInt("track-list/count", 0), k = 0;
    for (int i = 0; i < n && k < cap; i++) {
        char pr[64]; snprintf(pr, sizeof pr, "track-list/%d/type", i);
        char *ty = MpvStr(pr); BOOL sub = ty && !strcmp(ty, "sub"); if (ty) p_mpv_free(ty);
        if (!sub) continue;
        SubTrack *s = &t[k++]; memset(s, 0, sizeof(*s));
        snprintf(pr, sizeof pr, "track-list/%d/id", i); s->id = (int)MpvInt(pr, 0);
        snprintf(pr, sizeof pr, "track-list/%d/selected", i); { char *v = MpvStr(pr); s->sel = v && !strcmp(v, "yes"); if (v) p_mpv_free(v); }
        snprintf(pr, sizeof pr, "track-list/%d/external", i); { char *v = MpvStr(pr); s->ext = v && !strcmp(v, "yes"); if (v) p_mpv_free(v); }
        char *title, *lang;
        snprintf(pr, sizeof pr, "track-list/%d/title", i); title = MpvStr(pr);
        snprintf(pr, sizeof pr, "track-list/%d/lang", i); lang = MpvStr(pr);
        wchar_t *wt = title ? FromUtf8(title) : NULL, *wl = lang ? FromUtf8(lang) : NULL;
        const wchar_t *ln = NULL;
        if (wl) { if (!_wcsnicmp(wl, L"tr", 2)) ln = L"Türkçe"; else if (!_wcsnicmp(wl, L"en", 2)) ln = TR(L"İngilizce"); }
        if (wt && wt[0]) _snwprintf(s->label, 199, L"%ls%ls%ls%ls", wt, wl ? L" (" : L"", wl ? wl : L"", wl ? L")" : L"");
        else if (ln) _snwprintf(s->label, 199, L"%ls (%ls)", ln, wl);
        else if (wl && wl[0]) _snwprintf(s->label, 199, TR(L"Altyazı %d (%ls)"), k, wl);
        else _snwprintf(s->label, 199, TR(L"Altyazı %d"), k);
        s->label[199] = 0;
        if (s->ext) wcsncat(s->label, TR(L"  · dosya"), 199 - wcslen(s->label));
        free(wt); free(wl); if (title) p_mpv_free(title); if (lang) p_mpv_free(lang);
    }
    return k;
}
static void Osd(const wchar_t *w, int ms) { char *m = ToUtf8(w); char d[16]; snprintf(d, sizeof d, "%d", ms); if (m) { MpvCmd("show-text", m, d, NULL); free(m); } }
static const wchar_t *CurPath(void) { return (P.plpos >= 0 && P.plpos < P.n) ? P.items[P.plpos].path : (P.n ? P.items[0].path : NULL); }
// videonun indirildiği adres: önce dosyanın içindeki bilgi (yt-dlp --embed-metadata), yoksa kitaplık kaydı
static BOOL SourceUrl(wchar_t *out, int cap) {
    out[0] = 0;
    static const char *keys[] = { "metadata/by-key/purl", "metadata/by-key/comment", "metadata/by-key/PURL", "metadata/by-key/COMMENT" };
    for (int i = 0; i < 4 && !out[0]; i++) {
        char *v = MpvStr(keys[i]);
        if (v) { wchar_t *w = FromUtf8(v); if (UrlOk(w)) lstrcpynW(out, w, cap); free(w); p_mpv_free(v); }
    }
    const wchar_t *cur = CurPath();
    if (!out[0] && cur && g_root[0]) {
        wchar_t db[MAX_PATH]; PathJoin(db, g_root, L".vd\\meta.tsv");
        char *buf = ReadTextFile(db, 64u << 20), *want = ToUtf8(cur);
        if (buf && want) {
            size_t wl = strlen(want);
            for (char *line = buf; *line && !out[0];) {
                char *nl = strchr(line, '\n'); if (nl) *nl = 0;
                char *f[14] = { 0 }; int k = 0; char *c = line; f[k++] = c;
                while (*c && k < 14) { if (*c == '\t') { *c = 0; f[k++] = c + 1; } c++; }
                if (k >= 12 && strlen(f[1]) == wl && !_strnicmp(f[1], want, wl) && !strncmp(f[11], "http", 4)) { wchar_t *w = FromUtf8(f[11]); if (w) { lstrcpynW(out, w, cap); free(w); } }
                if (!nl) break; line = nl + 1;
            }
        }
        free(buf); free(want);
    }
    return UrlOk(out);
}
static BOOL AddSubFile(const wchar_t *file, BOOL select, BOOL quiet) {
    char *u = ToUtf8(file); if (!u || !P.mpv) { free(u); return FALSE; }
    const char *args[] = { "sub-add", u, select ? "select" : "auto", NULL };
    int r = p_mpv_command(P.mpv, args);
    free(u);
    if (r < 0 && !quiet) {
        wchar_t m[700]; const char *es = p_mpv_error_string ? p_mpv_error_string(r) : "?"; wchar_t *we = FromUtf8(es);
        _snwprintf(m, 699, TR(L"Altyazı dosyası açılamadı: %ls\n\n%ls\n\nDosya bozuk olabilir ya da desteklenmeyen bir biçimde olabilir (desteklenenler: SRT, VTT, ASS, SSA, SUB)."), file, we ? we : L"?"); m[699] = 0;
        free(we);
        Msg(P.wnd, m, MB_ICONWARNING);
    }
    return r >= 0;
}
static void LoadSubFile(void) {
    wchar_t f[MAX_PATH] = L"";
    OPENFILENAMEW of = { sizeof(of) }; of.hwndOwner = P.wnd; of.lpstrFile = f; of.nMaxFile = MAX_PATH;
    of.lpstrFilter = TR(L"Altyazı dosyaları (*.srt, *.vtt, *.ass, *.ssa, *.sub)\0*.srt;*.vtt;*.ass;*.ssa;*.sub;*.idx;*.sup\0Tüm dosyalar\0*.*\0");
    of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&of)) return;
    if (AddSubFile(f, TRUE, FALSE)) Osd(TR(L"Altyazı yüklendi"), 1500);
}
// kaynaktan altyazı indirme (arka planda yt-dlp)
typedef struct {
    wchar_t path[MAX_PATH], url[2048], saved[32][MAX_PATH];
    char *out;
    int count;
    DWORD error;
} SubJob;
static volatile LONG P_subBusy = 0;
static BOOL PlayerTemp(wchar_t *dir);
// Sadece bu işin ürettiği altyazıları al. Eski dosyaları değiştirme veya yeni indirme sayma.
static void SaveSubtitles(SubJob *j, const wchar_t *dir) {
    wchar_t pattern[MAX_PATH], base[MAX_PATH];
    PathJoin(pattern, dir, L"sub.*");
    lstrcpynW(base, j->path, MAX_PATH);
    wchar_t *dot = wcsrchr(base, L'.'), *bs = wcsrchr(base, L'\\');
    if (dot && (!bs || dot > bs)) *dot = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || _wcsnicmp(fd.cFileName, L"sub.", 4)) continue;
        if (wcslen(dir) + wcslen(fd.cFileName) + 2 > MAX_PATH) { j->error = ERROR_FILENAME_EXCED_RANGE; continue; }
        wchar_t src[MAX_PATH]; PathJoin(src, dir, fd.cFileName);
        const wchar_t *ext = wcsrchr(fd.cFileName, L'.'), *suffix = fd.cFileName + 3;
        if (j->out && (fd.nFileSizeLow || fd.nFileSizeHigh) && j->count < 32 &&
            (!_wcsicmp(ext, L".srt") || !_wcsicmp(ext, L".ass") || !_wcsicmp(ext, L".vtt"))) {
            if (wcslen(base) + wcslen(suffix) >= MAX_PATH) j->error = ERROR_FILENAME_EXCED_RANGE;
            else {
                wchar_t *dst = j->saved[j->count];
                wcscpy(dst, base); wcscat(dst, suffix);
                if (MoveFileExW(src, dst, MOVEFILE_COPY_ALLOWED)) { j->count++; continue; }
                j->error = GetLastError();
            }
        }
        DeleteFileW(src);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static DWORD WINAPI SubDlThread(LPVOID a) {
    SubJob *j = (SubJob *)a;
    wchar_t temp[MAX_PATH], dir[MAX_PATH];
    wchar_t js[MAX_PATH + 64] = L"", jp[MAX_PATH];
    if (DenoPath(jp)) _snwprintf(js, MAX_PATH + 63, L"--js-runtimes \"deno:%ls\" ", jp);
    const wchar_t *lc = LangCode(LangCur());
    wchar_t *cmd = (wchar_t *)malloc(sizeof(wchar_t) * 8192);
    if (cmd && PlayerTemp(temp) && GetTempFileNameW(temp, L"vds", 0, dir) && DeleteFileW(dir) && CreateDirectoryW(dir, NULL)) {
        _snwprintf(cmd, 8191, L"\"%ls\\yt-dlp.exe\" --ignore-config --no-colors --encoding utf-8 --skip-download --no-playlist --write-subs --write-auto-subs "
                   L"--sub-langs \"%ls.*,%ls,en.*,en,-live_chat\" --sleep-subtitles 1 --convert-subs srt --ffmpeg-location \"%ls\" %ls-P \"%ls\" -o \"sub.%%(ext)s\" -- \"%ls\"",
                   g_tools, lc, lc, g_tools, js, dir, j->url);
        cmd[8191] = 0;
        j->out = RunDiagnostics(cmd, g_tools, 180000);
        SaveSubtitles(j, dir);
        RemoveDirectoryW(dir);
    } else j->error = ERROR_WRITE_FAULT;
    free(cmd);
    if (!P.wnd || !PostMessageW(P.wnd, WM_APP + 78, 0, (LPARAM)j)) { free(j->out); free(j); InterlockedExchange(&P_subBusy, 0); }
    return 0;
}
static void SubDlDone(SubJob *j) {
    InterlockedExchange(&P_subBusy, 0);
    if (!CurPath() || lstrcmpiW(CurPath(), j->path)) { free(j->out); free(j); return; }
    int added = 0;
    for (int i = 0; i < j->count; i++) if (AddSubFile(j->saved[i], added == 0, TRUE)) added++;
    if (added) { Osd(TR(L"Altyazı indirildi ve açıldı"), 2000); }
    else if (j->count) Msg(P.wnd, TR(L"Bu altyazı açılamadı. Altyazı izi bozuk olabilir; dosyadan yüklemeyi dene."), MB_ICONWARNING);
    else if (j->error == ERROR_ALREADY_EXISTS || j->error == ERROR_FILE_EXISTS) Msg(P.wnd, TR(L"Bu klasörde bu adda bir dosya zaten var."), MB_ICONINFORMATION);
    else if (j->error) Msg(P.wnd, TR(L"Dosya yazılamadı."), MB_ICONWARNING);
    else if (!j->out) Msg(P.wnd, TR(L"altyazı dosyası indirilemedi"), MB_ICONWARNING);
    else {
        const wchar_t *why = TR(L"Bu video için sitede altyazı bulunamadı.");
        char *o = j->out; wchar_t last[300] = L"";
        if (o) {
            static char low[8192]; size_t ol = strlen(o);
            lstrcpynA(low, o + (ol > 8000 ? ol - 8000 : 0), sizeof low); CharLowerA(low);
            if (strstr(low, "429") || strstr(low, "too many")) why = TR(L"Site şu an çok fazla istek olduğunu söylüyor. Birkaç dakika sonra tekrar dene.");
            else if (strstr(low, "sign in") || strstr(low, "login") || strstr(low, "cookies")) why = TR(L"Site altyazı için giriş istiyor. Ana pencerede Seçenekler > Siteye giriş yap ile giriş yapıp tekrar dene.");
            else if (strstr(low, "unable to download webpage") || strstr(low, "getaddrinfo") || strstr(low, "timed out")) why = TR(L"Siteye bağlanılamadı. İnternet bağlantını kontrol et.");
            else if (!strstr(low, "no subtitles") && !strstr(low, "there are no")) {
                char *er = strstr(o, "ERROR:");
                if (er) { char ln[300]; int k = 0; while (er[k] && er[k] != '\n' && er[k] != '\r' && k < 299) { ln[k] = er[k]; k++; } ln[k] = 0; wchar_t *w = FromUtf8(ln); if (w) { lstrcpynW(last, w, 300); free(w); } }
            }
        }
        wchar_t m[900]; _snwprintf(m, 899, L"%ls%ls%ls", why, last[0] ? L"\n\n" : L"", last); m[899] = 0;
        Msg(P.wnd, m, MB_ICONINFORMATION);
    }
    free(j->out); free(j);
}
static void DownloadSubs(void) {
    const wchar_t *cur = CurPath();
    if (!cur) return;
    if (P_subBusy) { Osd(TR(L"Altyazı indiriliyor, lütfen bekle..."), 1500); return; }
    SubJob *j = (SubJob *)calloc(1, sizeof(SubJob)); if (!j) return;
    lstrcpynW(j->path, cur, MAX_PATH);
    if (!SourceUrl(j->url, 2048)) {
        free(j);
        Msg(P.wnd, TR(L"Bu videonun indirildiği adres bilinmiyor (ekran kaydı, editör çıktısı ya da başka programla indirilmiş olabilir), bu yüzden altyazı internetten alınamıyor.\n\n\"Altyazı dosyası yükle\" ile bilgisayarındaki bir .srt dosyasını açabilirsin."), MB_ICONINFORMATION);
        return;
    }
    InterlockedExchange(&P_subBusy, 1);
    Osd(TR(L"Altyazı indiriliyor..."), 3000);
    HANDLE t = CreateThread(NULL, 0, SubDlThread, j, 0, NULL);
    if (t) CloseHandle(t); else { InterlockedExchange(&P_subBusy, 0); free(j); }
}
static void SubMenu(BOOL keyboard) {
    if (!P.mpv) return;
    SubTrack t[32]; int n = SubTracks(t, 32);
    if (keyboard) {   // V tuşu: menü açmadan sıradakine geç
        if (!n) { Osd(TR(L"Bu videoda altyazı yok. Altyazı düğmesinden dosya yükleyebilir ya da kaynaktan indirebilirsin."), 3500); return; }
        int cur = -1; for (int i = 0; i < n; i++) if (t[i].sel) cur = i;
        int next = cur + 1;
        if (next >= n) { MpvSet("sid", "no"); Osd(TR(L"Altyazı kapalı"), 1200); }
        else { char b[16]; snprintf(b, sizeof b, "%d", t[next].id); MpvSet("sid", b); MpvSet("sub-visibility", "yes"); wchar_t m[260]; _snwprintf(m, 259, TR(L"Altyazı: %ls"), t[next].label); m[259] = 0; Osd(m, 1500); }
        return;
    }
    HMENU m = CreatePopupMenu();
    BOOL anySel = FALSE; for (int i = 0; i < n; i++) if (t[i].sel) anySel = TRUE;
    if (!n) {
        AppendMenuW(m, MF_STRING | MF_GRAYED, 9, TR(L"Bu videoda altyazı yok"));
        AppendMenuW(m, MF_STRING | MF_GRAYED, 9, TR(L"(indirirken \"Altyazı\" seçeneği kapalıydı ya da sitede altyazı yok)"));
    } else {
        AppendMenuW(m, MF_STRING | (anySel ? 0 : MF_CHECKED), 1, TR(L"Altyazı kapalı"));
        for (int i = 0; i < n; i++) AppendMenuW(m, MF_STRING | (t[i].sel ? MF_CHECKED : 0), 100 + i, t[i].label);
    }
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, 2, TR(L"Altyazı dosyası yükle (.srt, .vtt, .ass)..."));
    AppendMenuW(m, MF_STRING | (P_subBusy ? MF_GRAYED : 0), 3, P_subBusy ? TR(L"Altyazı indiriliyor...") : TR(L"Videonun sitesinden altyazı indir"));
    RECT br; GetWindowRect(P.btn[PB_SUB - PB_PREV], &br);
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_BOTTOMALIGN | TPM_RIGHTALIGN, br.right, br.top, 0, P.wnd, NULL);
    DestroyMenu(m);
    if (c == 1) { MpvSet("sid", "no"); Osd(TR(L"Altyazı kapalı"), 1200); }
    else if (c == 2) LoadSubFile();
    else if (c == 3) DownloadSubs();
    else if (c >= 100 && c < 100 + n) {
        char b[16]; snprintf(b, sizeof b, "%d", t[c - 100].id);
        if (p_mpv_set_property_string(P.mpv, "sid", b) < 0) Msg(P.wnd, TR(L"Bu altyazı açılamadı. Altyazı izi bozuk olabilir; dosyadan yüklemeyi dene."), MB_ICONWARNING);
        else { MpvSet("sub-visibility", "yes"); wchar_t w[260]; _snwprintf(w, 259, TR(L"Altyazı: %ls"), t[c - 100].label); w[259] = 0; Osd(w, 1500); }
    }
}
#ifdef VD_TEST
static void SubTestLog(void) {
    SubTrack t[32]; int n = SubTracks(t, 32); char b[120]; int sel = 0; for (int i = 0; i < n; i++) if (t[i].sel) sel = t[i].id;
    snprintf(b, sizeof b, "PLAYER SUBS count=%d selected=%d", n, sel); TestLog(b);
}
#endif
static void PlayerKey(WPARAM k) {
    BOOL shift = GetKeyState(VK_SHIFT) < 0;
    switch (k) {
    case VK_SPACE: MpvCmd("cycle", "pause", NULL, NULL); break;
    case VK_RIGHT: SeekBy(shift ? 60 : 10); break;
    case VK_LEFT: SeekBy(shift ? -60 : -10); break;
    case VK_UP: SetVol(P.vol + 5); break;
    case VK_DOWN: SetVol(P.vol - 5); break;
    case VK_OEM_6: case VK_OEM_PLUS: case VK_ADD: StepSpeed(1); break;
    case VK_OEM_4: case VK_OEM_MINUS: case VK_SUBTRACT: StepSpeed(-1); break;
    case VK_BACK: SetSpeed(1); break;
    case 'F': ToggleFs(); break;
    case VK_ESCAPE: if (P.fs) ToggleFs(); break;
    case 'M': MpvCmd("cycle", "mute", NULL, NULL); break;
    case 'N': MpvCmd("playlist-next", NULL, NULL, NULL); break;
    case 'P': MpvCmd("playlist-prev", NULL, NULL, NULL); break;
    case 'R': SetLoop(P.loop + 1); break;
    case 'L': P.showList = !P.showList; PlayerLayout(); InvalBtns(); break;
    case 'V': SubMenu(TRUE); break;
    }
}
static void ApplyEdit(void) {
    wchar_t t[32]; GetWindowTextW(P.edit, t, 32);
    for (wchar_t *c = t; *c; c++) if (*c == L',') *c = L'.';
    double v = wcstod(t, NULL);
    if (v > 0) SetSpeed(v);
    SetFocus(P.wnd);
    UpdateSpeedEdit();
}
static void ApplyVolEdit(BOOL focusBack) {
    wchar_t t[16]; GetWindowTextW(P.voledit, t, 16);
    int v = _wtoi(t);
    if (t[0] && v >= 0) SetVol(v);
    if (focusBack) SetFocus(P.wnd);
    UpdateVolEdit();
}
static void MpvWakeup(void *d) { (void)d; PostMessageW(P.wnd, WM_MPV, 0, 0); }

static void HandleMpvEvents(void) {
    while (P.mpv) {
        mpv_event *e = p_mpv_wait_event(P.mpv, 0);
        if (e->event_id == MPV_EVENT_NONE) break;
        if (e->event_id == MPV_EVENT_SHUTDOWN) break;
        if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            mpv_event_property *pr = (mpv_event_property *)e->data;
            if (!pr->data) continue;
            switch (e->reply_userdata) {
            case 1: P.pos = *(double *)pr->data; InvalBar(); break;
            case 2: P.dur = *(double *)pr->data; InvalBar(); break;
            case 3: P.paused = *(int *)pr->data;
                    SetWindowTextW(P.btn[PB_PLAY - PB_PREV], P.paused ? L"\uE768" : L"\uE769"); break;
            case 4: P.vol = *(double *)pr->data; UpdateVolEdit(); InvalBar(); break;
            case 5: P.muted = *(int *)pr->data; SetWindowTextW(P.btn[PB_MUTE - PB_PREV], P.muted ? L"\uE74F" : L"\uE767"); InvalBtns(); InvalBar(); break;
            case 6: P.speed = *(double *)pr->data; UpdateSpeedEdit(); InvalBtns(); InvalBar(); break;
            case 8: P.subOn = pr->format == MPV_FORMAT_STRING && strcmp(*(char **)pr->data, "no") != 0;
                    BtnLabels(); InvalBtns(); break;
            case 9: P.vw = (int)*(int64_t *)pr->data; ApplyAIScale(FALSE); break;
            case 10: P.vh = (int)*(int64_t *)pr->data; ApplyAIScale(FALSE); break;
            case 7: P.plpos = (int)*(int64_t *)pr->data;
                    if (P.plpos >= 0 && P.plpos < P.n) {
                        wchar_t t[MAX_PATH + 32]; wsprintfW(t, TR(L"%s — VideoDownloader"), P.items[P.plpos].name);
                        SetWindowTextW(P.wnd, t);
                        SendMessageW(P.lb, LB_SETCURSEL, P.plpos, 0);
                    }
                    InvalidateRect(P.lb, NULL, FALSE); InvalBar(); break;
            }
        } else if (e->event_id == MPV_EVENT_CLIENT_MESSAGE) {
            mpv_event_client_message *cm = (mpv_event_client_message *)e->data;
            if (cm->num_args >= 1) {
                const char *a = cm->args[0];
                if (!strcmp(a, "vd-fs")) ToggleFs();
                else if (!strcmp(a, "vd-ai")) SetAI(!P.ai, TRUE);
                else if (!strcmp(a, "vd-sub")) SubMenu(TRUE);
                else if (!strcmp(a, "vd-esc")) { if (P.fs) ToggleFs(); }
                else if (!strcmp(a, "vd-loop")) SetLoop(P.loop + 1);
                else if (!strcmp(a, "vd-list")) { P.showList = !P.showList; PlayerLayout(); InvalBtns(); }
                else if (!strcmp(a, "vd-slower")) StepSpeed(-1);
                else if (!strcmp(a, "vd-faster")) StepSpeed(1);
                else if (!strcmp(a, "vd-reset")) SetSpeed(1);
                else if (!strcmp(a, "vd-volup")) SetVol(P.vol + 5);
                else if (!strcmp(a, "vd-voldown")) SetVol(P.vol - 5);
            }
        }
    }
}

static HWND BtnP(HWND p, const wchar_t *t, int id) {
    HWND b = CreateWindowW(L"BUTTON", t, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 10, 10, p, (HMENU)(INT_PTR)id, NULL, NULL);
    int st = BST_GRAY;
    if (id == PB_PLAY) st = BST_GREEN;
    else if (id <= PB_NEXT || id == PB_SPDOWN || id == PB_SPUP) st = BST_BIGGRAY;
    BtnStyle(b, st, TRUE);
    return b;
}
static void SyncBtnStates(void) {
    for (int i = 0; i < 7; i++) BtnOn(P.btn[PB_SP025 - PB_PREV + i], fabs(P.speed - SP_PRESET[i]) < 1e-3);
    BtnOn(P.btn[PB_LOOP - PB_PREV], P.loop != 0);
    BtnOn(P.btn[PB_MUTE - PB_PREV], P.muted);
    BtnOn(P.btn[PB_LIST - PB_PREV], P.showList && P.n > 1);
    BtnOn(P.btn[PB_SUB - PB_PREV], P.subOn);
    BtnOn(P.btn[PB_AI - PB_PREV], P.ai);
}

static void ToggleFs(void);
static LRESULT CALLBACK VideoProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: { RECT r; GetClientRect(h, &r); HBRUSH b = (HBRUSH)GetStockObject(BLACK_BRUSH); FillRect((HDC)w, &r, b); return 1; }
    case WM_LBUTTONDOWN: SetFocus(P.wnd); MpvCmd("cycle", "pause", NULL, NULL); NoteActivity(); return 0;
    // çift tıklamanın ilk tıklaması videoyu duraklatmıştı: geri al ve tam ekran / pencere arasında geç
    case WM_LBUTTONDBLCLK: MpvCmd("cycle", "pause", NULL, NULL); ToggleFs(); return 0;
    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ClientToScreen(h, &pt);   // ekran koordinatı: zamanlayıcıyla aynı
        if (pt.x != P.lastPt.x || pt.y != P.lastPt.y) { P.lastPt = pt; NoteActivity(); }
        return 0;
    }
    case WM_MOUSEWHEEL: SetVol(P.vol + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? 5 : -5)); NoteActivity(); return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && P.barHidden) { SetCursor(NULL); return TRUE; }   // panel gizliyken imleç de gizlenir
        SetCursor(LoadCursor(NULL, IDC_ARROW)); return TRUE;
    }
    return DefWindowProcW(h, m, w, l);
}
static LRESULT CALLBACK PlayerProc(HWND h, UINT m, WPARAM w, LPARAM l);
// kontrol paneli: düğmelerin mesajlarını ana oynatıcı penceresine aktarır, sarma/ses çubuklarını kendisi işler
static void PlayerSeekMouse(int x, BOOL exact);
static void PlayerVolMouse(int x);
static LRESULT CALLBACK BarProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: PlayerPaint(); return 0;
    case WM_COMMAND: case WM_DRAWITEM: case WM_CTLCOLOREDIT: return PlayerProc(P.wnd, m, w, l);
    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) };
        RECT sr = P.seekR; InflateRect(&sr, 0, S(6));
        RECT vr = P.volR; InflateRect(&vr, S(6), S(10));
        SetFocus(P.wnd);
        if (PtInRect(&sr, pt)) { P.dragSeek = 1; SetCapture(h); PlayerSeekMouse(pt.x, FALSE); }
        else if (PtInRect(&vr, pt)) { P.dragVol = 1; SetCapture(h); PlayerVolMouse(pt.x); }
        return 0;
    }
    case WM_MOUSEMOVE:
        P.lastMove = GetTickCount();
        if (P.dragSeek) PlayerSeekMouse(GET_X_LPARAM(l), FALSE);
        else if (P.dragVol) PlayerVolMouse(GET_X_LPARAM(l));
        return 0;
    case WM_LBUTTONUP:
        if (P.dragSeek) PlayerSeekMouse(GET_X_LPARAM(l), TRUE);
        P.dragSeek = P.dragVol = 0; ReleaseCapture();
        return 0;
    case WM_MOUSEWHEEL: SetVol(P.vol + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? 5 : -5)); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void PlayerDrawListItem(DRAWITEMSTRUCT *d) {
    if (d->itemID == (UINT)-1 || (int)d->itemID >= P.n) return;
    BOOL cur = ((int)d->itemID == P.plpos);
    HBRUSH b = CreateSolidBrush(cur ? C_SELBG : ((d->itemState & ODS_SELECTED) ? C_PANEL2 : C_PANEL));
    FillRect(d->hDC, &d->rcItem, b); DeleteObject(b);
    if (cur) { RECT bar = d->rcItem; bar.right = bar.left + S(4); HBRUSH g = CreateSolidBrush(C_GREEN); FillRect(d->hDC, &bar, g); DeleteObject(g); }
    SetBkMode(d->hDC, TRANSPARENT);
    wchar_t num[16]; wsprintfW(num, L"%d", d->itemID + 1);
    RECT rn = d->rcItem; rn.left += S(10); rn.right = rn.left + S(30);
    SelectObject(d->hDC, g_fSmall); SetTextColor(d->hDC, C_GRAY);
    DrawTextW(d->hDC, num, -1, &rn, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    RECT r = d->rcItem; r.left += S(42); r.right -= S(8);
    SelectObject(d->hDC, cur ? g_fNorm : g_fSmall); SetTextColor(d->hDC, C_WHITE);
    DrawTextW(d->hDC, P.items[d->itemID].name, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}

static void PlayerSeekMouse(int x, BOOL exact) {
    if (P.dur <= 0) return;
    double f = (double)(x - P.seekR.left) / (P.seekR.right - P.seekR.left);
    if (f < 0) f = 0; if (f > 1) f = 1;
    P.pos = f * P.dur; InvalBar();
    SeekAbs(P.pos, exact);
}
static void PlayerVolMouse(int x) {
    double f = (double)(x - P.volR.left) / (P.volR.right - P.volR.left);
    if (f < 0) f = 0; if (f > 1) f = 1;
    SetVol(f * 150);
}

static LRESULT CALLBACK PlayerProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        P.wnd = h;
        static BOOL reg = FALSE;
        if (!reg) {
            WNDCLASSW wc = { 0 }; wc.lpfnWndProc = VideoProc; wc.hInstance = GetModuleHandleW(NULL);
            wc.lpszClassName = L"VDVideo"; wc.hCursor = NULL; wc.style = CS_DBLCLKS;
            RegisterClassW(&wc);
            WNDCLASSW wb = { 0 }; wb.lpfnWndProc = BarProc; wb.hInstance = GetModuleHandleW(NULL);
            wb.lpszClassName = L"VDPBar"; wb.hCursor = LoadCursor(NULL, IDC_ARROW);
            RegisterClassW(&wb); reg = TRUE;
        }
        P.video = CreateWindowW(L"VDVideo", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, NULL, NULL, NULL);
        P.bar = CreateWindowW(L"VDPBar", L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 10, 10, h, NULL, NULL, NULL);
        HWND hb = P.bar;
        P.lb = CreateWindowW(L"LISTBOX", L"", WS_CHILD | WS_VSCROLL | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
                             0, 0, 10, 10, h, (HMENU)PB_LB, NULL, NULL);
        P.edit = CreateWindowW(L"EDIT", L"1", WS_CHILD | WS_VISIBLE | ES_CENTER | ES_AUTOHSCROLL, 0, 0, 10, 10, hb, (HMENU)PB_EDIT, NULL, NULL);
        SendMessageW(P.edit, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
        const wchar_t *lab[] = { L"\uE892", TR(L"−10 sn"), L"\uE769", TR(L"+10 sn"), L"\uE893", L"\uE738", L"\uE710" };
        for (int i = 0; i < 7; i++) P.btn[i] = BtnP(hb, lab[i], PB_PREV + i);
        for (int i = 0; i < 7; i++) P.btn[PB_SP025 - PB_PREV + i] = BtnP(hb, SP_LABEL[i], PB_SP025 + i);
        P.btn[PB_LOOP - PB_PREV] = BtnP(hb, TR(L"\uE8EE  Döngü: Kapalı"), PB_LOOP);
        P.btn[PB_MUTE - PB_PREV] = BtnP(hb, L"\uE767", PB_MUTE);
        P.btn[PB_LIST - PB_PREV] = BtnP(hb, TR(L"\uE8FD  Liste"), PB_LIST);
        P.btn[PB_FS - PB_PREV] = BtnP(hb, TR(L"\uE740  Tam ekran"), PB_FS);
        P.btn[PB_SUB - PB_PREV] = BtnP(hb, TR(L"\uE7F0  Altyazı"), PB_SUB);
        P.btn[PB_AI - PB_PREV] = BtnP(hb, TR(L"\uE9F5  Netleştir (RTX)"), PB_AI);
        P.voledit = CreateWindowW(L"EDIT", L"100", WS_CHILD | WS_VISIBLE | ES_CENTER | ES_NUMBER, 0, 0, 10, 10, hb, (HMENU)PB_VOLEDIT, NULL, NULL);
        {
            const struct { int id; const wchar_t *t; } tips[] = {
                { PB_PREV, TR(L"Önceki video (P)") }, { PB_BACK, TR(L"10 saniye geri (←, Shift+← ile 60 sn)") }, { PB_PLAY, TR(L"Oynat / duraklat (Boşluk ya da videoya tıkla)") },
                { PB_FWD, TR(L"10 saniye ileri (→, Shift+→ ile 60 sn)") }, { PB_NEXT, TR(L"Sonraki video (N)") }, { PB_SPDOWN, TR(L"Yavaşlat ([ ya da -)") }, { PB_SPUP, TR(L"Hızlandır (] ya da +)") },
                { PB_LOOP, TR(L"Döngü: kapalı → bu video → tüm liste (R)") }, { PB_MUTE, TR(L"Sesi kapat / aç (M)") }, { PB_LIST, TR(L"Oynatma listesini göster / gizle (L)") },
                { PB_FS, TR(L"Tam ekran (F ya da videoya çift tıkla, çıkmak için Esc)") }, { PB_SUB, TR(L"Altyazıyı aç/kapat, dosyadan yükle ya da sitesinden indir (V: sıradaki altyazı)") },
                { PB_AI, TR(L"Yapay zeka ile netleştir: NVIDIA RTX Video Super Resolution (ekran kartı videoyu pencere boyutuna akıllıca büyütür) (Y)") },
            };
            for (size_t i = 0; i < sizeof(tips) / sizeof(tips[0]); i++) AddTip(P.btn[tips[i].id - PB_PREV], tips[i].t);
            for (int i = 0; i < 7; i++) AddTip(P.btn[PB_SP025 - PB_PREV + i], TR(L"Oynatma hızı (Backspace: 1x'e dön)"));
            AddTip(P.edit, TR(L"Hızı elle yaz (ör. 2.63) ve Enter'a bas"));
            AddTip(P.voledit, TR(L"Ses seviyesini elle yaz (0–150) ve Enter'a bas"));
        }
        SetTimer(h, 5, 300, NULL);
        SendMessageW(P.voledit, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
        SendMessageW(P.voledit, EM_SETLIMITTEXT, 3, 0);
        return 0;
    }
    case WM_SIZE: if (P.video) PlayerLayout(); return 0;
    case WM_GETMINMAXINFO: { MINMAXINFO *mm = (MINMAXINFO *)l; mm->ptMinTrackSize.x = S(1060); mm->ptMinTrackSize.y = S(480); return 0; }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: MainPaint(); return 0;
    case WM_MEASUREITEM: ((MEASUREITEMSTRUCT *)l)->itemHeight = S(36); return TRUE;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)l;
        if (d->CtlType == ODT_LISTBOX) PlayerDrawListItem(d); else DrawButton(d);
        return TRUE;
    }
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_EDIT); return (LRESULT)g_brEdit;
    case WM_CTLCOLORLISTBOX: SetBkColor((HDC)w, C_PANEL); return (LRESULT)g_brPanel;
    case WM_MOUSEMOVE: { POINT pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ClientToScreen(h, &pt);
        if (pt.x != P.lastPt.x || pt.y != P.lastPt.y) { P.lastPt = pt; NoteActivity(); } return 0; }
    case WM_TIMER:
        if (w == 5) {
            for (HWND c = GetWindow(P.video, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) if (IsWindowEnabled(c)) EnableWindow(c, FALSE);
            // fare panelin üstündeyken, sürüklenirken ya da video duraklatılmışken panel açık kalır
            POINT cp; GetCursorPos(&cp);
            if (cp.x != P.lastPt.x || cp.y != P.lastPt.y) { RECT wr; GetWindowRect(h, &wr); if (PtInRect(&wr, cp) && GetForegroundWindow() == h) { P.lastPt = cp; NoteActivity(); } }
            RECT br; GetWindowRect(P.bar, &br);
            BOOL overBar = !P.barHidden && PtInRect(&br, cp);
            BOOL keep = P.paused || overBar || P.dragSeek || P.dragVol || GetFocus() == P.edit || GetFocus() == P.voledit;
            if (!P.barHidden && !keep && GetTickCount() - P.lastMove > 2500) ShowBar(FALSE);
            if (P.barHidden && P.paused) ShowBar(TRUE);
        }
        return 0;
    case WM_MOUSEWHEEL: SetVol(P.vol + (GET_WHEEL_DELTA_WPARAM(w) > 0 ? 5 : -5)); return 0;
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == PB_EDIT) {
            if (HIWORD(w) == EN_KILLFOCUS) {   // Enter'a basmadan başka yere tıklanırsa da uygula
                wchar_t t[32]; GetWindowTextW(P.edit, t, 32);
                for (wchar_t *c = t; *c; c++) if (*c == L',') *c = L'.';
                double v = wcstod(t, NULL);
                if (v > 0 && fabs(v - P.speed) > 1e-3) SetSpeed(v); else UpdateSpeedEdit();
            }
            return 0;
        }
        if (id == PB_VOLEDIT) { if (HIWORD(w) == EN_KILLFOCUS) ApplyVolEdit(FALSE); return 0; }
        if (id == PB_LB) { if (HIWORD(w) == LBN_SELCHANGE || HIWORD(w) == LBN_DBLCLK) { GoTo((int)SendMessageW(P.lb, LB_GETCURSEL, 0, 0)); SetFocus(h); } return 0; }
        switch (id) {
        case PB_PREV: MpvCmd("playlist-prev", NULL, NULL, NULL); break;
        case PB_NEXT: MpvCmd("playlist-next", NULL, NULL, NULL); break;
        case PB_BACK: SeekBy(-10); break;
        case PB_FWD: SeekBy(10); break;
        case PB_PLAY: MpvCmd("cycle", "pause", NULL, NULL); break;
        case PB_SPDOWN: StepSpeed(-1); break;
        case PB_SPUP: StepSpeed(1); break;
        case PB_LOOP: SetLoop(P.loop + 1); break;
        case PB_MUTE: MpvCmd("cycle", "mute", NULL, NULL); break;
        case PB_LIST: P.showList = !P.showList; PlayerLayout(); InvalBtns(); break;
        case PB_FS: ToggleFs(); break;
        case PB_SUB: SubMenu(FALSE); break;
        case PB_AI: SetAI(!P.ai, TRUE); break;
        default: if (id >= PB_SP025 && id <= PB_SP4) SetSpeed(SP_PRESET[id - PB_SP025]);
        }
        SetFocus(h);
        return 0;
    }
    case WM_MPV: HandleMpvEvents(); return 0;
    case WM_APP + 77: ApplyAIScale(FALSE); return 0;
    case WM_APP + 78: SubDlDone((SubJob *)l); return 0;
#ifdef VD_TEST
    case WM_APP + 79: SubTestLog(); return 0;
#endif
    case WM_CLOSE:
        if (P.mpv) { p_mpv_terminate_destroy(P.mpv); P.mpv = NULL; }
        DestroyWindow(h);
        return 0;
    case WM_COPYDATA: {   // ana programdan yeni oynatma listesi geldi
        COPYDATASTRUCT *cd = (COPYDATASTRUCT *)l;
        wchar_t f[MAX_PATH];
        if (!cd || cd->dwData != 0x5644 || !cd->lpData || cd->cbData < 2 * sizeof(wchar_t) ||
            cd->cbData > sizeof(f) || cd->cbData % sizeof(wchar_t)) return FALSE;
        memcpy(f, cd->lpData, cd->cbData);
        size_t len = cd->cbData / sizeof(wchar_t);
        if (f[len-1] || wcslen(f) != len-1) return FALSE;
        PlayerOpenListFile(f);
        return TRUE;
    }
    case WM_DESTROY:
        free(P.items); P.items = NULL; P.n = 0; P.wnd = NULL; P.fs = 0;
        if (g_playerProc) PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void OpenPlayerLocal(PItem *items, int n, int start, const wchar_t *title) {
    if (n <= 0) return;
    if (!LoadMpv()) { Msg(NULL, TR(L"Oynatıcı motoru (libmpv) yüklenemedi. Antivirüs engellemiş olabilir; programı yeniden aç."), MB_ICONERROR); return; }
    // listeyi kopyala
    PItem *copy = (PItem *)malloc(sizeof(PItem) * n);
    if (!copy) { Msg(NULL, TR(L"Oynatma listesi hazırlanamadı."), MB_ICONERROR); return; }
    memcpy(copy, items, sizeof(PItem) * n);
    if (!P.wnd) {
        static BOOL reg = FALSE;
        if (!reg) {
            WNDCLASSW wc = { 0 }; wc.lpfnWndProc = PlayerProc; wc.hInstance = GetModuleHandleW(NULL);
            wc.lpszClassName = PLAYER_CLS; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
            wc.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
            RegisterClassW(&wc); reg = TRUE;
        }
        P.vol = 100; P.speed = 1; P.showList = 1; P.loop = 0; P.plpos = -1;
        RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        int ww = S(1280), wh = S(780);
        if (ww > wa.right - wa.left) ww = wa.right - wa.left;
        if (wh > wa.bottom - wa.top) wh = wa.bottom - wa.top;
        HWND pw = CreateWindowW(PLAYER_CLS, APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                wa.left + (wa.right - wa.left - ww) / 2, wa.top + (wa.bottom - wa.top - wh) / 2, ww, wh, NULL, NULL, NULL, NULL);
        if (!pw) { free(copy); return; }
        BOOL dark = TRUE; DwmSetWindowAttribute(pw, 20, &dark, sizeof(dark));
        P.items = copy; P.n = n;
        PlayerLayout();
        // mpv'yi kendi penceremize göm
        P.mpv = p_mpv_create();
        if (!P.mpv) { DestroyWindow(pw); Msg(NULL, TR(L"Oynatıcı başlatılamadı."), MB_ICONERROR); HataBildir(L"Oynatıcı başlatılamadı (mpv_create)", NULL); return; }
        char wid[32]; snprintf(wid, sizeof(wid), "%lld", (long long)(INT_PTR)P.video);
        p_mpv_set_option_string(P.mpv, "wid", wid);
        const char *opts[][2] = {
            { "config", "no" }, { "load-scripts", "no" }, { "ytdl", "no" }, { "terminal", "no" },
            { "osc", "no" }, { "input-default-bindings", "no" }, { "input-vo-keyboard", "no" }, { "input-cursor", "no" },
            { "window-dragging", "no" }, { "keep-open", "yes" }, { "idle", "yes" }, { "force-window", "yes" },
            { "hwdec", "auto-safe" }, { "deband", "yes" }, { "volume-max", "150" }, { "osd-bar", "no" }, { "osd-font-size", "40" },
            { "osd-duration", "900" }, { "cursor-autohide", "no" },
            { "sub-auto", "fuzzy" }, { "slang", "tr,tur,en,eng" }, { "sub-font-size", "44" },
            // 0.01x - 100x arası her hızda ses (varsayılan sınır 0.25x - 8x)
            { "af", "scaletempo2=min-speed=0.01:max-speed=100" },
        };
        for (size_t i = 0; i < sizeof(opts) / sizeof(opts[0]); i++) p_mpv_set_option_string(P.mpv, opts[i][0], opts[i][1]);
        P.ai = GetSettingInt(L"OynaticiNetlestir", HasNvidia() ? 1 : 0); P.aiScale = 0;
        AIOptions(TRUE);
        // NVIDIA ekran kartı görüntüyü çiziyorsa mpv'nin en kaliteli ölçekleme ayarları (ewa_lanczossharp vb.); Intel'de kare düşmesin diye varsayılan
        if (P.ai && HasNvidia()) p_mpv_set_option_string(P.mpv, "profile", "high-quality");
#ifdef VD_TEST
        { wchar_t *up = NULL; if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Downloads, 0, NULL, &up))) { wchar_t lp[MAX_PATH]; wsprintfW(lp, L"%s\\vd_player_log.txt", up); char *u = ToUtf8(lp); p_mpv_set_option_string(P.mpv, "log-file", u); free(u); CoTaskMemFree(up); } }
#endif
        if (p_mpv_initialize(P.mpv) < 0) {
            // ekran kartı seçenekleri bu bilgisayarda kabul edilmediyse güvenli ayarlarla bir kez daha dene
            p_mpv_terminate_destroy(P.mpv); P.mpv = p_mpv_create();
            if (P.mpv) {
                char wid2[32]; snprintf(wid2, sizeof wid2, "%lld", (long long)(intptr_t)P.video);
                p_mpv_set_option_string(P.mpv, "wid", wid2);
                for (size_t i = 0; i < sizeof(opts) / sizeof(opts[0]); i++) if (strcmp(opts[i][0], "af")) p_mpv_set_option_string(P.mpv, opts[i][0], opts[i][1]);
                P.ai = 0;
            }
            if (!P.mpv || p_mpv_initialize(P.mpv) < 0) {
                if (P.mpv) p_mpv_terminate_destroy(P.mpv);
                P.mpv = NULL; DestroyWindow(pw); Msg(NULL, TR(L"Oynatıcı başlatılamadı (video motoru açılamadı). Programı kapatıp yeniden açmayı dene."), MB_ICONERROR);
                HataBildir(L"Oynatıcı başlatılamadı (mpv_initialize)", NULL); return;
            }
        }
        // mpv'nin kendi penceresi devre dışı bırakılır (zamanlayıcıda); böylece tıklamalar bizim video alanımıza gelir
        // video alanı odaktayken klavye kısayolları (mpv kendi penceresinde yakalar)
        static const char *kb[][2] = {
            { "SPACE", "cycle pause" }, { "RIGHT", "seek 10" }, { "LEFT", "seek -10" },
            { "Shift+RIGHT", "seek 60" }, { "Shift+LEFT", "seek -60" },
            { "UP", "script-message vd-volup" }, { "DOWN", "script-message vd-voldown" },
            { "m", "cycle mute" }, { "M", "cycle mute" }, { "n", "playlist-next" }, { "N", "playlist-next" },
            { "p", "playlist-prev" }, { "P", "playlist-prev" },
            { "f", "script-message vd-fs" }, { "F", "script-message vd-fs" }, { "ESC", "script-message vd-esc" },
            { "r", "script-message vd-loop" }, { "R", "script-message vd-loop" },
            { "l", "script-message vd-list" }, { "L", "script-message vd-list" },
            { "[", "script-message vd-slower" }, { "]", "script-message vd-faster" },
            { "-", "script-message vd-slower" }, { "+", "script-message vd-faster" },
            { "BS", "script-message vd-reset" }, { "y", "script-message vd-ai" }, { "Y", "script-message vd-ai" }, { "v", "script-message vd-sub" }, { "V", "script-message vd-sub" },
        };
        for (size_t i = 0; i < sizeof(kb) / sizeof(kb[0]); i++) MpvCmd("keybind", kb[i][0], kb[i][1], NULL);
        p_mpv_observe_property(P.mpv, 1, "time-pos", MPV_FORMAT_DOUBLE);
        p_mpv_observe_property(P.mpv, 2, "duration", MPV_FORMAT_DOUBLE);
        p_mpv_observe_property(P.mpv, 3, "pause", MPV_FORMAT_FLAG);
        p_mpv_observe_property(P.mpv, 4, "volume", MPV_FORMAT_DOUBLE);
        p_mpv_observe_property(P.mpv, 5, "mute", MPV_FORMAT_FLAG);
        p_mpv_observe_property(P.mpv, 6, "speed", MPV_FORMAT_DOUBLE);
        p_mpv_observe_property(P.mpv, 7, "playlist-pos", MPV_FORMAT_INT64);
        p_mpv_observe_property(P.mpv, 8, "sid", MPV_FORMAT_STRING);
        p_mpv_observe_property(P.mpv, 9, "video-params/w", MPV_FORMAT_INT64);
        p_mpv_observe_property(P.mpv, 10, "video-params/h", MPV_FORMAT_INT64);
        p_mpv_set_wakeup_callback(P.mpv, MpvWakeup, NULL);
        ShowWindow(pw, SW_SHOW);
    } else {
        free(P.items); P.items = copy; P.n = n;
        if (IsIconic(P.wnd)) ShowWindow(P.wnd, SW_RESTORE);
        SetForegroundWindow(P.wnd);
    }
    lstrcpynW(P.title, title ? title : L"", MAX_PATH);
    // listeyi listbox'a ve mpv'ye yükle
    SendMessageW(P.lb, LB_RESETCONTENT, 0, 0);
    for (int i = 0; i < n; i++) SendMessageW(P.lb, LB_ADDSTRING, 0, (LPARAM)L"");
    MpvCmd("playlist-clear", NULL, NULL, NULL);
    for (int i = 0; i < n; i++) {
        char *u = ToUtf8(items[i].path);
        MpvCmd("loadfile", u, i == 0 ? "replace" : "append", NULL);
        free(u);
    }
    MpvSet("speed", "1");        // her açılışta 1x
    MpvSet("volume", "100");     // her açılışta ses %100 (1x)
    MpvSet("mute", "no");
    MpvSet("pause", "no");
    SetLoop(P.loop);
    if (start > 0) GoTo(start);
    P.barHidden = 0; P.lastMove = GetTickCount();
    PlayerLayout();
    SetFocus(P.wnd);
}

// ---------- bağımsız oynatıcı süreci ----------
// Ana program listeyi geçici bir dosyaya yazar ve "VideoDownloader.exe --oynat <dosya>" ile ayrı bir süreç başlatır.
// Böylece ana program kapansa da video oynamaya devam eder. Açık bir oynatıcı varsa liste ona gönderilir.
static BOOL PlayerTemp(wchar_t *dir) {
    DWORD len = GetTempPathW(MAX_PATH, dir);
    return len && len < MAX_PATH - 32;
}
static BOOL ActiveListPath(wchar_t *out) {
    wchar_t dir[MAX_PATH];
    if (!PlayerTemp(dir)) return FALSE;
    PathJoin(out, dir, L"vd_oynatici_aktif.txt");
    return TRUE;
}
// Only the temporary handoff files generated by OpenPlayer belong to us.
static BOOL PlayerHandoff(const wchar_t *file) {
    wchar_t dir[MAX_PATH];
    if (!file || !PlayerTemp(dir) || _wcsnicmp(file, dir, wcslen(dir))) return FALSE;
    const wchar_t *name = file + wcslen(dir);
    if (wcsncmp(name, L"vd_oynat_", 9)) return FALSE;
    name += 9;
    size_t pid = wcsspn(name, L"0123456789");
    if (!pid || pid > 10 || name[pid] != L'_') return FALSE;
    name += pid + 1;
    size_t tick = wcsspn(name, L"0123456789");
    return tick && tick <= 10 && !wcscmp(name + tick, L".txt");
}
static BOOL WriteListFile(const wchar_t *file, PItem *items, int n, int start, const wchar_t *title) {
    wchar_t dir[MAX_PATH], tmp[MAX_PATH];
    if (!PlayerTemp(dir) || !GetTempFileNameW(dir, L"vdp", 0, tmp)) return FALSE;
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (f == INVALID_HANDLE_VALUE) { DeleteFileW(tmp); return FALSE; }
    WORD bom = 0xFEFF; BOOL ok = WriteBytes(f, &bom, 2);
    wchar_t hdr[MAX_PATH + 32]; _snwprintf(hdr, MAX_PATH + 31, L"%d\n%.*ls\n", start, MAX_PATH - 1, title ? title : L""); hdr[MAX_PATH + 31] = 0;
    ok = ok && WriteBytes(f, hdr, lstrlenW(hdr) * 2);
    for (int i = 0; i < n; i++) {
        wchar_t ln[MAX_PATH * 2 + 4]; _snwprintf(ln, MAX_PATH * 2 + 3, L"%.*ls\t%.*ls\n", MAX_PATH - 1, items[i].path, MAX_PATH - 1, items[i].name); ln[MAX_PATH * 2 + 3] = 0;
        if (!(ok = ok && WriteBytes(f, ln, lstrlenW(ln) * 2))) break;
    }
    return CommitFile(f, tmp, file, ok);
}
// dosyayı oku: start, title, öğeler. Çağıran free() eder.
static PItem *ReadListFile(const wchar_t *file, int *n, int *start, wchar_t *title) {
    *n = 0; *start = 0; title[0] = 0;
    HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(f, &size) || size.QuadPart < 2 || size.QuadPart > 64 * 1024 * 1024 || size.QuadPart % 2) {
        CloseHandle(f); return NULL;
    }
    DWORD sz = (DWORD)size.QuadPart, rd = 0;
    wchar_t *buf = malloc(sz + sizeof(wchar_t));
    BOOL ok = buf && ReadFile(f, buf, sz, &rd, NULL) && rd == sz;
    CloseHandle(f);
    if (!ok || *buf != 0xFEFF || buf[rd/2-1] != L'\n' || wmemchr(buf, 0, rd/2)) { free(buf); return NULL; }
    buf[rd/2] = 0;
    wchar_t *p = buf + 1;
    size_t lines = 0;
    for (wchar_t *q = p; *q; ++q) if (*q == L'\n') ++lines;
    if (lines < 3 || lines - 2 > (128u << 20) / sizeof(PItem)) { free(buf); return NULL; }
    PItem *it = calloc(lines - 2, sizeof(PItem));
    if (!it) { free(buf); return NULL; }
    int ln = 0;
    while (*p) {
        wchar_t *e = wcschr(p, L'\n'); if (e) *e = 0;
        if (ln == 0) *start = _wtoi(p);
        else if (ln == 1) lstrcpynW(title, p, MAX_PATH);
        else if (*p) {
            wchar_t *t = wcschr(p, L'\t');
            if (!t || t == p || t-p >= MAX_PATH || wcslen(t+1) >= MAX_PATH) {
                free(it); free(buf); *n = 0; return NULL;
            }
            *t = 0;
            lstrcpynW(it[*n].name, t+1, MAX_PATH);
            lstrcpynW(it[*n].path, p, MAX_PATH); (*n)++;
        }
        ln++;
        if (!e) break; p = e + 1;
    }
    free(buf);
    return it;
}
void PlayerOpenListFile(const wchar_t *file) {
    if (!PlayerHandoff(file)) return;
    int n, start; wchar_t title[MAX_PATH];
    PItem *it = ReadListFile(file, &n, &start, title);
    if (!it) return;
    if (g_playerProc) DeleteFileW(file);
    if (n > 0) {
        OpenPlayerLocal(it, n, start < n ? start : 0, title);
        wchar_t act[MAX_PATH];
        if (ActiveListPath(act)) WriteListFile(act, it, n, 0, title);     // ana programın "bu dosya oynatılıyor mu" sorusu için
        if (P.wnd) { if (IsIconic(P.wnd)) ShowWindow(P.wnd, SW_RESTORE); SetForegroundWindow(P.wnd); }
    }
    free(it);
}
int PlayerProcessMain(const wchar_t *file) {
    g_playerProc = TRUE;
    PlayerOpenListFile(file);
    if (!P.wnd) return 1;
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (PlayerHandleKey(&msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    wchar_t act[MAX_PATH]; if (ActiveListPath(act)) DeleteFileW(act);
    return 0;
}
void OpenPlayer(PItem *items, int n, int start, const wchar_t *title) {
    if (n <= 0) { Msg(NULL, TR(L"Oynatılacak video yok."), MB_ICONINFORMATION); return; }
    if (!g_ready) { Msg(NULL, TR(L"Program hâlâ hazırlanıyor, birkaç saniye bekle."), MB_ICONINFORMATION); return; }
    wchar_t tmp[MAX_PATH], file[MAX_PATH]; if (!PlayerTemp(tmp)) return;
    wsprintfW(file, L"%svd_oynat_%lu_%lu.txt", tmp, GetCurrentProcessId(), GetTickCount());
    if (!WriteListFile(file, items, n, start, title)) { Msg(NULL, TR(L"Oynatma listesi hazırlanamadı."), MB_ICONERROR); return; }
    HWND ex = FindWindowW(PLAYER_CLS, NULL);
    if (ex) {   // açık oynatıcıya yeni listeyi gönder
        COPYDATASTRUCT cd = { 0x5644, (DWORD)((lstrlenW(file) + 1) * 2), file };
        DWORD_PTR r = 0;
        AllowSetForegroundWindow(ASFW_ANY);
        if (SendMessageTimeoutW(ex, WM_COPYDATA, 0, (LPARAM)&cd, SMTO_ABORTIFHUNG, 4000, &r) && r) return;
    }
    wchar_t exe[MAX_PATH], cmd[MAX_PATH * 3];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    wsprintfW(cmd, L"\"%s\" --oynat \"%s\"", exe, file);
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi;
    AllowSetForegroundWindow(ASFW_ANY);
    if (CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    } else {
        // program dosyası açıkken taşındı/yeniden adlandırıldıysa ayrı oynatıcı süreci başlatılamaz: oynatıcıyı bu süreçte aç
        DeleteFileW(file);
        OpenPlayerLocal(items, n, start, title);
    }
}


BOOL PlayerIsOpen(void) { return P.wnd != NULL || FindWindowW(PLAYER_CLS, NULL) != NULL; }
BOOL PlayerUses(const wchar_t *path) {
    if (!FindWindowW(PLAYER_CLS, NULL)) return FALSE;
    wchar_t act[MAX_PATH], title[MAX_PATH]; if (!ActiveListPath(act)) return FALSE;
    int n, st; PItem *it = ReadListFile(act, &n, &st, title);
    if (!it) return FALSE;
    size_t L = wcslen(path); BOOL used = FALSE;
    for (int i = 0; i < n && !used; i++) if (L < MAX_PATH && !_wcsnicmp(it[i].path, path, L) && (!it[i].path[L] || it[i].path[L] == L'\\')) used = TRUE;
    free(it);
    return used;
}
// oynatıcıyı kapat ve dosyayı bırakana kadar bekle (silme / yeniden adlandırma öncesi)
void PlayerClose(void) {
    HWND ex = FindWindowW(PLAYER_CLS, NULL);
    if (!ex) return;
    DWORD pid = 0; GetWindowThreadProcessId(ex, &pid);
    HANDLE ph = OpenProcess(SYNCHRONIZE, FALSE, pid);
    PostMessageW(ex, WM_CLOSE, 0, 0);
    if (ph) { WaitForSingleObject(ph, 4000); CloseHandle(ph); }
}
BOOL PlayerHandleKey(MSG *msg) {
    if (!P.wnd || msg->message != WM_KEYDOWN) return FALSE;
    if (msg->hwnd != P.wnd && !IsChild(P.wnd, msg->hwnd)) return FALSE;
    if (msg->hwnd == P.edit) {
        if (msg->wParam == VK_RETURN) { ApplyEdit(); return TRUE; }
        if (msg->wParam == VK_ESCAPE) { SetFocus(P.wnd); UpdateSpeedEdit(); return TRUE; }
        return FALSE;
    }
    if (msg->hwnd == P.voledit) {
        if (msg->wParam == VK_RETURN) { ApplyVolEdit(TRUE); return TRUE; }
        if (msg->wParam == VK_ESCAPE) { SetFocus(P.wnd); UpdateVolEdit(); return TRUE; }
        return FALSE;
    }
    PlayerKey(msg->wParam);
    return TRUE;
}

// ---------- editör önizlemesi için paylaşılan mpv yardımcıları ----------
mpv_handle *MpvCreateEmbedded(HWND wid, BOOL audioOnly) {
    if (!LoadMpv()) return NULL;
    mpv_handle *h = p_mpv_create();
    if (!h) return NULL;
    if (!audioOnly) { char w[32]; snprintf(w, sizeof(w), "%lld", (long long)(INT_PTR)wid); p_mpv_set_option_string(h, "wid", w); }
    const char *opts[][2] = {
        { "config", "no" }, { "load-scripts", "no" }, { "ytdl", "no" }, { "terminal", "no" }, { "osc", "no" },
        { "input-default-bindings", "no" }, { "input-vo-keyboard", "no" }, { "window-dragging", "no" },
        { "keep-open", "yes" }, { "idle", "yes" }, { "hwdec", "auto-safe" }, { "deband", "yes" }, { "osd-level", "0" },
        { "af", "scaletempo2=min-speed=0.01:max-speed=100" }, { "hr-seek", "yes" }, { "gapless-audio", "yes" }, { "prefetch-playlist", "yes" },
    };
    for (size_t i = 0; i < sizeof(opts) / sizeof(opts[0]); i++) p_mpv_set_option_string(h, opts[i][0], opts[i][1]);
    if (audioOnly) { p_mpv_set_option_string(h, "vid", "no"); p_mpv_set_option_string(h, "force-window", "no"); }
    else p_mpv_set_option_string(h, "force-window", "yes");
    if (p_mpv_initialize(h) < 0) { p_mpv_terminate_destroy(h); return NULL; }
    return h;
}
void MpvCmdH(mpv_handle *h, const char *a0, const char *a1, const char *a2, const char *a3, const char *a4) {
    if (!h) return;
    const char *args[6] = { a0, a1, a2, a3, a4, NULL };
    p_mpv_command(h, args);
}
void MpvSetH(mpv_handle *h, const char *prop, const char *val) { if (h) p_mpv_set_property_string(h, prop, val); }
void MpvObserveH(mpv_handle *h, uint64_t id, const char *name, mpv_format f) { if (h) p_mpv_observe_property(h, id, name, f); }
mpv_event *MpvWaitH(mpv_handle *h) { return p_mpv_wait_event(h, 0); }
void MpvWakeupH(mpv_handle *h, void (*cb)(void *), void *d) { if (h) p_mpv_set_wakeup_callback(h, cb, d); }
void MpvDestroyH(mpv_handle *h) { if (h) p_mpv_terminate_destroy(h); }
void MpvCmdArrH(mpv_handle *h, const char **args) { if (h) p_mpv_command(h, args); }
BOOL MpvHookAddH(mpv_handle *h, uint64_t id, const char *name) { return h && p_mpv_hook_add && p_mpv_hook_add(h, id, name, 0) >= 0; }
void MpvHookContinueH(mpv_handle *h, uint64_t id) { if (h && p_mpv_hook_continue) p_mpv_hook_continue(h, id); }
BOOL MpvGetIntH(mpv_handle *h, const char *prop, int64_t *v) { return h && p_mpv_get_property && p_mpv_get_property(h, prop, MPV_FORMAT_INT64, v) >= 0; }
