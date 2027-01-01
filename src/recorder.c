// VideoDownloader - ekran kaydı (Bandicam benzeri)
// Görüntü: ffmpeg gfxcapture (Windows Graphics Capture; olmazsa ddagrab, en son gdigrab)
// Ses: audio.c (WASAPI) -> boru -> ffmpeg   Duraklatma: parçalar halinde kayıt, sonda birleştirme
// 5.3: oyun tam ekrana geçince / çözünürlük değişince ffmpeg kapanırsa kayıt yeni parçayla kendiliğinden sürer.
#include "images.h"
#include "ui.h"
#include <commdlg.h>

BOOL AudStart(BOOL sys, BOOL mic, const wchar_t *micId, HANDLE pipe, HANDLE ready, volatile double *vStart);
void AudStop(void);
int AudListMics(wchar_t names[][128], wchar_t ids[][256], int max);

enum { ID_R_START = 600, ID_R_PAUSE, ID_R_STOP, ID_R_SRC, ID_R_FPS, ID_R_Q, ID_R_CUR, ID_R_SYS, ID_R_MIC, ID_R_MICDEV,
       ID_R_DIR, ID_R_BUF, ID_R_MIN, ID_R_SHOW, ID_R_SHOT,
       // İş parçacıklarından gelen sonuçlar. Eskiden 713-717 idi; 713 editörün "Dışa aktar"
       // düğmesinin numarası olduğundan o düğme hiç çalışmıyordu (tests/test_commands.py bunu denetler).
       ID_R_SAVED = 650, ID_R_FAILED, ID_R_REPLAY_OK, ID_R_REPLAY_FAIL, ID_R_NOTMOVED, ID_R_RECOVERED };
#define HK_START 1
#define HK_PAUSE 2
#define HK_REPLAY 3
#define TIMER_BUF 12
#define TIMER_REC 7

static HWND B_start, B_pause, B_stop, B_src, B_fps, B_q, B_cur, B_sys, B_mic, B_micdev, B_dir, B_buf, B_min, B_show, B_shot;
static int R_srcType = 0;
static volatile int R_segDda = 0, R_segNv = 0, R_segMeth = 4;
static int R_method = -1;   // -1: henüz denenmedi   // ddagrab: Masaüstü Çoğaltma (GPU) ile gerçek 60 FPS            // 0 tam ekran, 1 pencere, 2 bölge
static RECT R_rect;                  // ekran veya bölge (fiziksel piksel)
static wchar_t R_winTitle[256], R_srcLabel[300];
static HWND R_winHwnd = NULL;        // pencere kaydında seçilen pencere (başlığı değişse de takip edilir)
static HMONITOR R_hmon = NULL;       // tam ekran kaydında seçilen monitör
static int R_cap = -1;               // yakalama: 1 Windows Graphics Capture (gfxcapture), 0 ddagrab, -1 denenmedi
static volatile int R_segGfx = 0;    // çalışan parça gfxcapture mı
static int R_quickFails = 0;         // art arda kısa sürede kapanan parça sayısı
static BOOL R_sessGdi = FALSE;       // bu kayıtta ekran kartıyla yakalama tutunamadı: klasik yönteme geçildi
#define R_MAXSEG 256
// Kodek: 0 H.264, 1 HEVC (H.265, aynı kalitede ~%40-50 küçük), 2 AV1 (daha da küçük). İlk kayıtta kodlayıcının desteklediği en verimlisi seçilir.
static int R_after = 1;
// Anlık tekrar (ShadowPlay/OBS'teki gibi): arka planda sürekli kayıt, F8 ile son 30 saniye dosyaya
static int R_bufOn = 0;               // ayar: KayitTekrar
static BOOL R_bufMode = FALSE, R_bufActive = FALSE;
static int R_gopSec = 10;
static BOOL R_bufSaving;
static wchar_t R_bufDir[MAX_PATH], R_bufLast[MAX_PATH];
#define BUF_SEG 2                     // parça süresi (sn)
#define BUF_WRAP 25                   // halka tampon: 25 x 2 sn = 50 sn
#define BUF_KEEP 30                   // F8: son 30 sn              // kayıt bitince AV1 ile küçült (KayitSonraKucult)
static int R_codec = -1;             // bu bilgisayarda bulunan en verimli kodek (KayitKodek)
static int R_bicim = 0;              // kullanıcı tercihi: 0 otomatik (en küçük dosya), 1 H.264 (en uyumlu)
static volatile int R_segCodec = 0;  // çalışan parçanın kodeği
static int R_segCodecs[R_MAXSEG];
static int R_fps = 30, R_q = 1, R_cursor = 1, R_sys = 1, R_mic = 0, R_ask = 0, R_min = 1;
static wchar_t R_micId[256], R_micName[128] = L"Varsayılan mikrofon";
static int R_state = 0;              // 0 boşta, 1 kayıtta, 2 duraklatıldı, 3 kaydediliyor
static int R_nvenc = -1;             // -1 bilinmiyor
static PROCESS_INFORMATION R_pi;
static HANDLE R_in = NULL;           // ffmpeg stdin (ses veya 'q')
static BOOL R_hasAudio = FALSE;
static wchar_t R_tmpDir[MAX_PATH], R_segs[R_MAXSEG][MAX_PATH];
static int R_nseg = 0;
static ULONGLONG R_startTick = 0, R_accum = 0;
static wchar_t R_lastFile[MAX_PATH];
static HANDLE R_ready = NULL, R_logThread = NULL;
static volatile double R_vStart = 0;

// ffmpeg'in çıktısını okuyup günlüğe yazar; "Input #0 ... start: X" satırından ilk karenin saat zamanını alır
typedef struct { HANDLE rd; LONG seg; } LogArg;
static volatile LONG R_segNo = 0;    // hemen duraklatılıp sürdürülen kayıtta eski parçanın geç gelen satırı yeni parçayı kaydırmasın
static DWORD WINAPI LogThread(LPVOID p) {
    LogArg arg = *(LogArg *)p; free(p);
    HANDLE rd = arg.rd;
    wchar_t logp[MAX_PATH]; PathJoin(logp, R_tmpDir, L"ffmpeg_gunluk.txt");
    HANDLE lf = CreateFileW(logp, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    char buf[4096], line[1024]; int ln = 0, inInput0 = 0; DWORD got, wr;
    while (ReadFile(rd, buf, sizeof(buf), &got, NULL) && got > 0) {
        if (lf != INVALID_HANDLE_VALUE) WriteFile(lf, buf, got, &wr, NULL);
        for (DWORD i = 0; i < got; i++) {
            char c = buf[i];
            if (c == '\n' || c == '\r') {
                line[ln] = 0; ln = 0;
                if (arg.seg != R_segNo) continue;
                if (strstr(line, "Input #0")) {
                    inInput0 = 1;
                    if (R_segDda && R_vStart == 0) {   // zaman damgaları 0'dan başlar: ilk kare şu andan hemen önce yakalandı
                        FILETIME ft; GetSystemTimePreciseAsFileTime(&ft);
                        ULONGLONG u = ((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
                        R_vStart = (double)(u - 116444736000000000ULL) / 1e7 - 0.005; SetEvent(R_ready);
                    }
                }
                else if (strstr(line, "Input #1")) inInput0 = 0;
                if (inInput0 && R_vStart == 0) {
                    char *s = strstr(line, "start: ");
                    if (s) { double v = atof(s + 7); if (v > 1e8) { R_vStart = v; SetEvent(R_ready); } }
                }
            } else if (ln < 1023) line[ln++] = c;
        }
    }
    if (lf != INVALID_HANDLE_VALUE) CloseHandle(lf);
    CloseHandle(rd);
    return 0;
}

// ---------- ayarlar ----------
static void RecLoad(void) {
    R_fps = GetSettingInt(L"KayitFPS", 30); R_q = GetSettingInt(L"KayitKalite", 1); if (R_q < 0 || R_q > 3) R_q = 1;
    R_cursor = GetSettingInt(L"KayitImlec", 1); R_sys = GetSettingInt(L"KayitSistemSesi", 1);
    R_bicim = GetSettingInt(L"KayitBicim", 0);
    R_after = GetSettingInt(L"KayitSonraKucult", 1);
    R_mic = GetSettingInt(L"KayitMikrofon", 0); R_ask = GetSettingInt(L"KayitSor", 0); R_min = GetSettingInt(L"KayitKucult", 1);
    GetPrivateProfileStringW(L"Ayarlar", L"KayitMikId", L"", R_micId, 256, g_ini);
    GetPrivateProfileStringW(L"Ayarlar", L"KayitMikAd", TR(L"Varsayılan mikrofon"), R_micName, 128, g_ini);
}
static void PrimaryMonitor(void) {
    R_srcType = 0;
    MONITORINFO mi = { sizeof(mi) };
    POINT pt = { 0, 0 };
    R_hmon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    GetMonitorInfoW(R_hmon, &mi);
    R_rect = mi.rcMonitor;
    wsprintfW(R_srcLabel, TR(L"Tam ekran (%dx%d)"), R_rect.right - R_rect.left, R_rect.bottom - R_rect.top);
}
static void UpdateLabels(void) {
    wchar_t t[400];
    wsprintfW(t, TR(L"Kaynak:  %.120s  ▾"), R_srcLabel); SetWindowTextW(B_src, t);
    wsprintfW(t, TR(L"Kare hızı:  %d FPS  ▾"), R_fps); SetWindowTextW(B_fps, t);
    static const wchar_t *Q[4] = { L"Düşük", L"Orta", L"Yüksek", L"Çok yüksek" };
    wsprintfW(t, TR(L"Kalite:  %s%s  ▾"), TR(Q[R_q]), R_bicim == 1 ? L", H.264" : L""); SetWindowTextW(B_q, t);
    SetWindowTextW(B_cur, R_cursor ? TR(L"Fare imleci: GÖSTER") : TR(L"Fare imleci: GİZLE")); BtnOn(B_cur, R_cursor);
    SetWindowTextW(B_sys, R_sys ? TR(L"Bilgisayar sesi: AÇIK") : TR(L"Bilgisayar sesi: KAPALI")); BtnOn(B_sys, R_sys);
    SetWindowTextW(B_mic, R_mic ? TR(L"Mikrofon: AÇIK") : TR(L"Mikrofon: KAPALI")); BtnOn(B_mic, R_mic);
    wsprintfW(t, TR(L"Mikrofon:  %.80s  ▾"), R_micId[0] ? R_micName : TR(L"Varsayılan mikrofon")); SetWindowTextW(B_micdev, t);
    const wchar_t *bs = wcsrchr(g_dirR, L'\\');
    wsprintfW(t, TR(L"Kayıt yeri:  %.80s  ▾"), bs ? bs + 1 : g_dirR); SetWindowTextW(B_dir, t);
    SetWindowTextW(B_buf, R_bufOn ? TR(L"Anlık tekrar: AÇIK") : TR(L"Anlık tekrar: KAPALI")); BtnOn(B_buf, R_bufOn);
    SetWindowTextW(B_min, R_min ? TR(L"Kayıt başlayınca pencereyi küçült: EVET") : TR(L"Kayıt başlayınca pencereyi küçült: HAYIR")); BtnOn(B_min, R_min);
    BOOL idle = (R_state == 0);
    HWND cfg[] = { B_src, B_fps, B_q, B_cur, B_sys, B_mic, B_micdev };
    for (int i = 0; i < 7; i++) { EnableWindow(cfg[i], idle); InvalidateRect(cfg[i], NULL, FALSE); }
    EnableWindow(B_micdev, idle && R_mic);
    InvalidateRect(B_dir, NULL, FALSE); InvalidateRect(B_buf, NULL, FALSE); InvalidateRect(B_min, NULL, FALSE);
    SetWindowTextW(B_start, R_state == 0 ? TR(L"●  KAYDI BAŞLAT  (F9)") : R_state == 3 ? TR(L"KAYDEDİLİYOR...") : TR(L"■  KAYDI BİTİR  (F9)"));
    BtnOn(B_start, R_state == 3);
    SetWindowTextW(B_pause, R_state == 2 ? TR(L"▶  DEVAM ET  (F10)") : TR(L"❚❚  DURAKLAT  (F10)"));
    EnableWindow(B_pause, R_state == 1 || R_state == 2);
    EnableWindow(B_stop, R_state == 1 || R_state == 2);
    InvalidateRect(B_start, NULL, FALSE);
}

// ---------- kodlayıcı testi ----------
static int TryFF(const wchar_t *args) {
    static wchar_t cmd[1200];
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error %s", g_tools, args);
    return RunHidden(cmd, g_tools, 15000) == 0;
}
// bu bilgisayarda hangi yakalama/kodlama yolunun çalıştığını bir kerelik dene (birkaç saniye)
// Kodlayıcı ayarları. fam: 0 Intel QSV, 1 NVIDIA NVENC, 2 AMD AMF, 3 yazılım (x264). q: 0 düşük, 1 orta, 2 yüksek.
// Kalite değerleri her kodek için ayrı: HEVC/AV1 aynı sayıda daha az bit harcar, ayrıca hareketsiz sahnelerde bit hızı kendiliğinden düşer.
#define REC_TV709 L"setparams=range=tv:color_primaries=bt709:color_trc=bt709:colorspace=bt709"
static void BuildVenc(wchar_t *venc, int fam, int codec, int q, int fps, int maxk) {
    int g = fps * R_gopSec;
    if (fam == 0) {
        // -profile:v main: ekran BGRA geldiği için QSV aksi halde HEVC 4:4:4 (Rext) üretir; bu hem iki kat büyük dosya demek hem de çoğu oynatıcıda/telefonda açılmaz
        // Ölçüm (12.12, Iris Xe, GTA 5 kaydı): HEVC 27 ≈ H.264 26 kalitesine yakın, ~%35-40 daha küçük dosya
        static const int GQ[3][4] = { { 30, 26, 21, 17 }, { 31, 27, 23, 19 }, { 32, 28, 24, 20 } };
        int gq = GQ[codec][q];
        if (codec == 2) wsprintfW(venc, L"-c:v av1_qsv -profile:v main -preset medium -global_quality %d -g %d", gq, g);
        else if (codec == 1) wsprintfW(venc, L"-c:v hevc_qsv -profile:v main -preset medium -global_quality %d -bf 2 -g %d", gq, g);
        else wsprintfW(venc, L"-c:v h264_qsv -preset medium -global_quality %d -look_ahead 0 -bf 2 -g %d", gq, g);
    } else if (fam == 1) {
        static const int CQ[3][4] = { { 33, 29, 24, 19 }, { 34, 30, 26, 21 }, { 36, 32, 28, 23 } };
        static const wchar_t *EN[3] = { L"h264_nvenc", L"hevc_nvenc", L"av1_nvenc" };
        int mk = codec == 0 ? maxk : codec == 1 ? maxk * 6 / 10 : maxk / 2;
        wsprintfW(venc, L"-c:v %s -preset p5 -tune hq -rc vbr -cq %d -b:v 0 -maxrate %dk -bufsize %dk -spatial-aq 1 -rc-lookahead 20 -bf 2 -g %d",
                  EN[codec], CQ[codec][q], mk, mk * 2, g);
    } else if (fam == 2) {
        int gq = (q == 0 ? 30 : q == 1 ? 26 : q == 2 ? 21 : 17) + (codec == 1 ? 2 : 0);
        if (codec == 1) wsprintfW(venc, L"-c:v hevc_amf -usage transcoding -quality balanced -rc cqp -qp_i %d -qp_p %d -g %d", gq - 2, gq, g);
        else wsprintfW(venc, L"-c:v h264_amf -usage transcoding -quality balanced -rc cqp -qp_i %d -qp_p %d -qp_b %d -g %d", gq - 2, gq, gq + 2, g);
    } else {
        int vq = q == 0 ? 30 : q == 1 ? 27 : q == 2 ? 22 : 18;
        wsprintfW(venc, L"-c:v libx264 -preset %s -crf %d -maxrate %dk -bufsize %dk -g %d -x264-params ref=2:bframes=3", fps > 30 ? L"superfast" : L"veryfast", vq, maxk, maxk * 2, g);
    }
}
// en verimli kodeği dene: önce AV1, sonra HEVC (AMD'de AV1 denenmez)
static int ProbeCodec(int fam, const wchar_t *srcChain) {
    wchar_t a[900], v[400];
    for (int c = 2; c >= 1; c--) {
        if (fam == 2 && c == 2) continue;
        if (fam == 3) break;
        BuildVenc(v, fam, c, 1, 30, 8000);
        wsprintfW(a, L"-f lavfi -i %s -frames:v 30 %s -f null -", srcChain, v);
        if (TryFF(a)) return c;
    }
    return 0;
}
// Önce Windows Graphics Capture (oyunlar tam ekrana geçse, çözünürlük değişse de kopmaz), olmazsa ddagrab.
static const wchar_t *CAP_TEST[2] = { L"ddagrab=output_idx=0:framerate=30", L"gfxcapture=monitor_idx=0:max_framerate=30:display_border=0" };
static DWORD WINAPI MethodTest(LPVOID p) {
    (void)p;
    int m = 4, cap = 0;
    wchar_t a[700];
    for (int c = 1; c >= 0 && m == 4; c--) {
        const wchar_t *src = CAP_TEST[c];
        wsprintfW(a, L"-f lavfi -i %s,hwmap=derive_device=qsv,format=qsv -frames:v 8 -c:v h264_qsv -preset medium -global_quality 26 -look_ahead 0 -bf 2 -f null -", src);
        if (TryFF(a)) { m = 0; cap = c; break; }
        wsprintfW(a, L"-f lavfi -i %s -frames:v 8 -c:v h264_nvenc -preset p5 -tune hq -rc vbr -cq 29 -b:v 0 -spatial-aq 1 -rc-lookahead 20 -bf 2 -f null -", src);
        if (TryFF(a)) { m = 1; cap = c; break; }
        wsprintfW(a, L"-f lavfi -i %s -frames:v 8 -c:v h264_amf -usage transcoding -quality balanced -rc cqp -qp_i 24 -qp_p 26 -qp_b 28 -f null -", src);
        if (TryFF(a)) { m = 2; cap = c; break; }
        wsprintfW(a, L"-f lavfi -i %s,hwdownload,format=bgra -frames:v 8 -f null -", src);
        if (TryFF(a)) { m = 3; cap = c; break; }
    }
    int codec = 0;
    if (m <= 2) {
        const wchar_t *src = CAP_TEST[cap];
        if (m == 0) wsprintfW(a, L"%s,hwmap=derive_device=qsv,format=qsv", src); else lstrcpynW(a, src, 700);
        codec = ProbeCodec(m, a);
    } else if (m == 3 && R_nvenc == 1) {
        wsprintfW(a, L"%s,hwdownload,format=bgra", CAP_TEST[cap]);
        codec = ProbeCodec(1, a);
    }
    R_method = m; R_cap = cap; R_codec = codec;
    SaveSettingInt(L"KayitYontemSurum", 6); SaveSettingInt(L"KayitYontem", m); SaveSettingInt(L"KayitYakalama", cap); SaveSettingInt(L"KayitKodek", codec);
    return 0;
}
static DWORD WINAPI NvencTest(LPVOID p) {
    (void)p;
    wchar_t cmd[1024];
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -f lavfi -i color=black:s=320x240:d=0.3,format=bgra -c:v h264_nvenc -preset p5 -tune hq -rc vbr -cq 29 -b:v 0 -spatial-aq 1 -rc-lookahead 20 -bf 2 -f null -", g_tools);
    R_nvenc = (RunHidden(cmd, g_tools, 15000) == 0) ? 1 : 0;
    return 0;
}

// ---------- bölge seçme penceresi ----------
static RECT S_sel; static POINT S_a; static BOOL S_drag, S_done, S_ok;
static LRESULT CALLBACK SelProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_LBUTTONDOWN: S_drag = TRUE; S_a.x = GET_X_LPARAM(l); S_a.y = GET_Y_LPARAM(l); SetRect(&S_sel, S_a.x, S_a.y, S_a.x, S_a.y); SetCapture(h); return 0;
    case WM_MOUSEMOVE:
        if (S_drag) { int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
            SetRect(&S_sel, min(S_a.x, x), min(S_a.y, y), max(S_a.x, x), max(S_a.y, y)); InvalidateRect(h, NULL, FALSE); }
        return 0;
    case WM_LBUTTONUP: S_drag = FALSE; ReleaseCapture(); S_ok = (S_sel.right - S_sel.left > 40 && S_sel.bottom - S_sel.top > 40); S_done = TRUE; return 0;
    case WM_RBUTTONDOWN: case WM_KEYDOWN: S_ok = FALSE; S_done = TRUE; return 0;
    case WM_SETCURSOR: SetCursor(LoadCursor(NULL, IDC_CROSS)); return TRUE;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT cr; GetClientRect(h, &cr);
        FillRectC(dc, &cr, RGB(20, 20, 20));
        if (S_sel.right > S_sel.left) {
            FillRectC(dc, &S_sel, RGB(255, 0, 255));        // saydam renk anahtarı -> seçili alan görünür
            HBRUSH g = CreateSolidBrush(C_GREEN);
            FrameRect(dc, &S_sel, g); RECT r2 = S_sel; InflateRect(&r2, 1, 1); FrameRect(dc, &r2, g); InflateRect(&r2, 1, 1); FrameRect(dc, &r2, g);
            DeleteObject(g);
            wchar_t t[64]; wsprintfW(t, L"%d x %d", S_sel.right - S_sel.left, S_sel.bottom - S_sel.top);
            TextAt(dc, S_sel.left + 6, S_sel.top - S(24) > 0 ? S_sel.top - S(24) : S_sel.bottom + 4, t, g_fNorm, C_WHITE);
        }
        RECT tip = { 0, S(30), cr.right, S(70) };
        SelectObject(dc, g_fBig); SetTextColor(dc, C_WHITE); SetBkMode(dc, TRANSPARENT);
        DrawTextW(dc, TR(L"Kaydedilecek alanı fareyle sürükleyerek seç.  (Vazgeçmek için Esc veya sağ tık)"), -1, &tip, DT_CENTER | DT_SINGLELINE);
        EndPaint(h, &ps); return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}
BOOL SelectRegion(RECT *out) {
    static BOOL reg = FALSE;
    if (!reg) { WNDCLASSW wc = { 0 }; wc.lpfnWndProc = SelProc; wc.hInstance = GetModuleHandleW(NULL); wc.lpszClassName = L"VDSel"; RegisterClassW(&wc); reg = TRUE; }
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    ShowWindow(g_hwnd, SW_MINIMIZE);
    Sleep(250);
    HWND h = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"VDSel", L"", WS_POPUP, vx, vy, vw, vh, NULL, NULL, NULL, NULL);
    if (!h) { ShowWindow(g_hwnd,SW_RESTORE); return FALSE; }
    SetLayeredWindowAttributes(h, RGB(255, 0, 255), 140, LWA_ALPHA | LWA_COLORKEY);
    S_done = S_ok = S_drag = FALSE; SetRectEmpty(&S_sel);
    ShowWindow(h, SW_SHOW); SetForegroundWindow(h); SetFocus(h);
    MSG msg;
    while (!S_done && GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    DestroyWindow(h);
    ShowWindow(g_hwnd, SW_RESTORE); SetForegroundWindow(g_hwnd);
    if (!S_ok) return FALSE;
    *out = S_sel; OffsetRect(out, vx, vy);
    return TRUE;
}

// ---------- kaynak menüsü ----------
typedef struct { HMENU m; int n; HWND w[60]; } WinEnum;
static BOOL CALLBACK EnumWin(HWND h, LPARAM l) {
    WinEnum *e = (WinEnum *)l;
    if (e->n >= 60 || !IsWindowVisible(h) || GetWindow(h, GW_OWNER) || h == g_hwnd) return TRUE;
    if (GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    BOOL cloaked = FALSE; DwmGetWindowAttribute(h, 14 /*DWMWA_CLOAKED*/, &cloaked, sizeof(cloaked)); if (cloaked) return TRUE;
    wchar_t t[256]; if (GetWindowTextW(h, t, 256) <= 0) return TRUE;
    if (!wcscmp(t, L"Program Manager")) return TRUE;
    wchar_t lbl[120]; lstrcpynW(lbl, t, 100); if (wcslen(t) > 99) wcscat(lbl, L"...");
    AppendMenuW(e->m, MF_STRING, 300 + e->n, MenuEsc(lbl));
    e->w[e->n++] = h;
    return TRUE;
}
typedef struct { HMENU m; int n; RECT r[16]; } MonEnum;
static BOOL CALLBACK EnumMon(HMONITOR hm, HDC dc, LPRECT rc, LPARAM l) {
    (void)hm; (void)dc;
    MonEnum *e = (MonEnum *)l;
    if (e->n >= 16) return FALSE;
    wchar_t t[80]; wsprintfW(t, TR(L"Ekran %d  (%dx%d)"), e->n + 1, rc->right - rc->left, rc->bottom - rc->top);
    AppendMenuW(e->m, MF_STRING, 200 + e->n, t);
    e->r[e->n++] = *rc;
    return TRUE;
}
static void SourceMenu(void) {
    HMENU m = CreatePopupMenu(), mon = CreatePopupMenu(), win = CreatePopupMenu();
    MonEnum me; memset(&me, 0, sizeof(me)); me.m = mon;
    EnumDisplayMonitors(NULL, NULL, EnumMon, (LPARAM)&me);
    WinEnum we; memset(&we, 0, sizeof(we)); we.m = win;
    EnumWindows(EnumWin, (LPARAM)&we);
    if (!we.n) AppendMenuW(win, MF_STRING | MF_GRAYED, 0, TR(L"(açık pencere yok)"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)mon, TR(L"Tam ekran"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)win, TR(L"Bir pencere"));
    AppendMenuW(m, MF_STRING, 100, TR(L"Ekranda bir bölge seç..."));
    RECT br; GetWindowRect(B_src, &br);
    int c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL);
    DestroyMenu(m);
    if (c >= 200 && c < 200 + me.n) {
        R_srcType = 0; R_rect = me.r[c - 200]; R_hmon = MonitorFromRect(&R_rect, MONITOR_DEFAULTTONEAREST);
        wsprintfW(R_srcLabel, TR(L"Tam ekran %d (%dx%d)"), c - 199, R_rect.right - R_rect.left, R_rect.bottom - R_rect.top);
    } else if (c >= 300 && c < 300 + we.n) {
        R_srcType = 1; R_winHwnd = we.w[c - 300]; GetWindowTextW(we.w[c - 300], R_winTitle, 256);
        wsprintfW(R_srcLabel, TR(L"Pencere: %.80s"), R_winTitle);
    } else if (c == 100) {
        RECT r;
        if (SelectRegion(&r)) {
            R_srcType = 2; R_rect = r;
            R_rect.right = R_rect.left + ((R_rect.right - R_rect.left) & ~1);
            R_rect.bottom = R_rect.top + ((R_rect.bottom - R_rect.top) & ~1);
            wsprintfW(R_srcLabel, TR(L"Bölge (%dx%d)"), R_rect.right - R_rect.left, R_rect.bottom - R_rect.top);
        }
    }
    UpdateLabels();
}
static void MicMenu(void) {
    static wchar_t names[16][128], ids[16][256];
    int n = AudListMics(names, ids, 16);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING | (R_micId[0] ? 0 : MF_CHECKED), 1, TR(L"Varsayılan mikrofon"));
    for (int i = 0; i < n; i++) AppendMenuW(m, MF_STRING | (!lstrcmpW(ids[i], R_micId) ? MF_CHECKED : 0), 10 + i, MenuEsc(names[i]));
    if (!n) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, TR(L"(mikrofon bulunamadı)"));
    RECT br; GetWindowRect(B_micdev, &br);
    int c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL);
    DestroyMenu(m);
    if (c == 1) { R_micId[0] = 0; lstrcpyW(R_micName, TR(L"Varsayılan mikrofon")); }
    else if (c >= 10 && c < 10 + n) { lstrcpynW(R_micId, ids[c - 10], 256); lstrcpynW(R_micName, names[c - 10], 128); }
    else return;
    SaveSetting(L"KayitMikId", R_micId); SaveSetting(L"KayitMikAd", R_micName);
    UpdateLabels();
}

// ---------- kayıt ----------
static BOOL StartSegment(void) {
    if (!R_bufMode && R_nseg >= R_MAXSEG) return FALSE;
    wchar_t seg[MAX_PATH], nm[32], segArg[MAX_PATH + 160];
    wsprintfW(nm, L"parca%02d.mkv", R_nseg);
    PathJoin(seg, R_tmpDir, nm);
    if (R_bufMode) wsprintfW(segArg, L"-f segment -segment_time %d -segment_wrap %d -segment_format mpegts -reset_timestamps 1 \"%s\\t%%03d.ts\"", BUF_SEG, BUF_WRAP, R_bufDir);
    else wsprintfW(segArg, L"\"%s\"", seg);
    static wchar_t cmd[4096];
    wchar_t input[800], venc[400];
    // Kalite: x264 crf / NVENC cq. Ayrıca en kötü durum için bit hızı tavanı (piksel x fps ile orantılı)
    double bpp = R_q == 0 ? 0.025 : R_q == 1 ? 0.04 : R_q == 2 ? 0.09 : 0.2;
    int rw = (R_srcType == 1) ? 1920 : R_rect.right - R_rect.left, rh = (R_srcType == 1) ? 1080 : R_rect.bottom - R_rect.top;
    // Düşük kalitede 720p'den büyük görüntü 720p'ye küçültülür (dosya ~2 kat küçülür)
    BOOL down = (R_q == 0 && rh > 720);
    int ow = down ? (int)((double)rw * 720 / rh) : rw, oh = down ? 720 : rh;
    int maxk = (int)((double)ow * oh * R_fps * bpp / 1000); if (maxk < 600) maxk = 600;
    // Yöntem merdiveni (bu bilgisayarda çalışan en iyisi seçilir, sonuç ayarlara kaydedilir):
    //  0: ekran kartıyla yakalama + Intel Quick Sync kodlama (kareler hiç ana belleğe inmez, işlemci boş, kesintisiz 60 FPS)
    //  1: ekran kartıyla yakalama + NVIDIA NVENC (görüntüyü NVIDIA sürüyorsa)   2: ... + AMD AMF
    //  3: ekran kartıyla yakalama, kareler belleğe indirilir + NVENC ya da x264
    //  4: klasik GDI yakalama (pencere kaydı ve diğer her şey başarısız olursa)
    RECT prim = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    { MONITORINFO mi = { sizeof(mi) }; POINT pt = { 0, 0 }; if (GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &mi)) prim = mi.rcMonitor; }
    BOOL onPrim = R_rect.left >= prim.left && R_rect.top >= prim.top && R_rect.right <= prim.right && R_rect.bottom <= prim.bottom;
    // Windows Graphics Capture her monitörü ve tek pencereyi ekran kartıyla yakalayabilir; ddagrab yalnızca birincil ekranı
    BOOL gfx = (R_cap == 1) && !R_sessGdi;
    int meth = R_sessGdi ? 4 : gfx ? R_method : ((R_srcType == 1 || !onPrim) ? 4 : R_method);
    R_segMeth = meth;
    R_segDda = meth <= 3;
    R_segGfx = R_segDda && gfx;
    BOOL useNv = (meth == 3 || meth == 4) && R_nvenc == 1;
    R_segNv = useNv;
    wchar_t dda[400] = L"";
    if (R_segGfx) {
        // Çıkış boyutu sabitlenir; oyun çözünürlüğünü değiştirse de görüntü bu boyuta sığdırılır (parçalar birleştirilebilir kalır)
        if (R_srcType == 1)
            wsprintfW(dda, L"gfxcapture=hwnd=%I64u:max_framerate=%d:capture_cursor=%d:display_border=0:resize_mode=scale_aspect:width=%d:height=%d",
                      (unsigned long long)(UINT_PTR)R_winHwnd, R_fps, R_cursor, -2, -2);
        else {
            MONITORINFO mi = { sizeof(mi) };
            HMONITOR hm = MonitorFromRect(&R_rect, MONITOR_DEFAULTTONEAREST);
            GetMonitorInfoW(hm, &mi);
            int cl = R_rect.left - mi.rcMonitor.left, ct = R_rect.top - mi.rcMonitor.top;
            int cr = mi.rcMonitor.right - R_rect.right, cb = mi.rcMonitor.bottom - R_rect.bottom;
            if (cl < 0) cl = 0; if (ct < 0) ct = 0; if (cr < 0) cr = 0; if (cb < 0) cb = 0;
            wsprintfW(dda, L"gfxcapture=hmonitor=%I64u:max_framerate=%d:capture_cursor=%d:display_border=0:resize_mode=scale_aspect:"
                           L"crop_left=%d:crop_top=%d:crop_right=%d:crop_bottom=%d:width=%d:height=%d",
                      (unsigned long long)(UINT_PTR)hm, R_fps, R_cursor, cl, ct, cr, cb, ow & ~1, oh & ~1);
        }
        // Yakalama açılırken ilk 2-4 kare 30-140 ms geç gelir (23.12 ölçüldü). Kaydın sıfır anı ilk karenin gelişinden
        // hesaplandığı için ses o kadar önde kalıyordu. O kareler atılınca sapma 2-7 ms'ye iner.
        wcscat(dda, L",trim=start_frame=6");
    } else if (R_segDda) {
        int w = (R_rect.right - R_rect.left) & ~1, hh = (R_rect.bottom - R_rect.top) & ~1;
        BOOL full = (R_rect.left == prim.left && R_rect.top == prim.top && R_rect.right == prim.right && R_rect.bottom == prim.bottom);
        if (full) wsprintfW(dda, L"ddagrab=output_idx=0:framerate=%d:draw_mouse=%d", R_fps, R_cursor);
        else wsprintfW(dda, L"ddagrab=output_idx=0:framerate=%d:draw_mouse=%d:offset_x=%d:offset_y=%d:video_size=%dx%d",
                       R_fps, R_cursor, R_rect.left - prim.left, R_rect.top - prim.top, w, hh);
    }
    // kodek: kullanıcı "H.264" seçtiyse ya da kodlayıcı desteklemiyorsa H.264
    int codec = (R_bicim == 1 || R_codec < 0) ? 0 : R_codec;
    if (R_bufMode && codec == 2) codec = 1;   // anlık tekrarın mpegts parçaları AV1 taşıyamaz: dosyada yalnız ses kalıyordu
    if (meth == 4 || (meth == 3 && !useNv)) codec = 0;   // yazılım kodlama gerçek zamanda yalnızca H.264
    R_segCodec = codec;
    BOOL vfNeeded = TRUE;
    switch (meth) {
    case 0:
        // Renk aralığı: QSV ekran görüntüsünü sınırlı aralığa (16-235, BT.709) çeviriyor ama dosyayı "tam aralık" diye etiketliyordu.
        // Oynatıcılar bu yüzden siyahı gri, beyazı kirli gösteriyordu (soluk, düşük kaliteli görüntü). Etiket burada düzeltilir (13.12 ölçüldü).
        if (down && !R_segGfx) wsprintfW(input, L"-f lavfi -i \"%s,hwmap=derive_device=qsv,format=qsv,vpp_qsv=w=%d:h=%d,%s\"", dda, ow & ~1, oh & ~1, REC_TV709);
        else wsprintfW(input, L"-f lavfi -i \"%s,hwmap=derive_device=qsv,format=qsv,%s\"", dda, REC_TV709);
        BuildVenc(venc, 0, codec, R_q, R_fps, maxk);
        vfNeeded = FALSE; break;
    case 1:
        wsprintfW(input, L"-f lavfi -i \"%s\"", dda);
        BuildVenc(venc, 1, codec, R_q, R_fps, maxk);
        vfNeeded = FALSE; break;
    case 2:
        wsprintfW(input, L"-f lavfi -i \"%s\"", dda);
        BuildVenc(venc, 2, codec, R_q, R_fps, maxk);
        vfNeeded = FALSE; break;
    default:
        if (meth == 3) wsprintfW(input, L"-f lavfi -i \"%s,hwdownload,format=bgra\"", dda);
        else if (R_srcType == 1) wsprintfW(input, L"-f gdigrab -framerate %d -draw_mouse %d -i hwnd=%I64u", R_fps, R_cursor, (unsigned long long)(UINT_PTR)R_winHwnd);
        else wsprintfW(input, L"-f gdigrab -framerate %d -draw_mouse %d -offset_x %d -offset_y %d -video_size %dx%d -i desktop", R_fps, R_cursor, R_rect.left, R_rect.top, R_rect.right - R_rect.left, R_rect.bottom - R_rect.top);
        BuildVenc(venc, useNv ? 1 : 3, codec, R_q, R_fps, maxk);
        break;
    }
    R_hasAudio = R_sys || R_mic;
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -hide_banner -nostats -loglevel info -y -probesize 32 -analyzeduration 0 %s ", g_tools, input);
    if (R_hasAudio) wcscat(cmd, L"-probesize 32 -analyzeduration 0 -f f32le -ar 48000 -ac 2 -i pipe:0 ");   // ses girişini 5 sn inceleyip görüntüyü bekletmesin
    wchar_t tail[900];
    // sabit kare hızı: yakalama zamanlamasındaki küçük oynamalar kare kaybına değil, düzgün 60 FPS'ye dönüşür
    wchar_t cfr[48]; wsprintfW(cfr, L"-fps_mode cfr -r %d", R_fps);
    if (vfNeeded)   // NVENC BGRA kareleri kendisi YUV'ye çevirir (işlemcide dönüştürme yapılmaz)
        wsprintfW(tail, L"-vf \"crop=trunc(iw/2)*2:trunc(ih/2)*2%s%s\" %s %s %s %s %s",
                  (down && !R_segGfx) ? L",scale=-2:720:flags=bicubic" : L"", useNv ? L"" : L",scale=out_color_matrix=bt709:out_range=tv",
                  cfr, venc, useNv ? L"" : L"-pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv", R_hasAudio ? L"-c:a aac -b:a 128k -shortest -shortest_buf_duration 0.25" : L"", segArg);
    else wsprintfW(tail, L"%s %s %s %s", cfr, venc, R_hasAudio ? L"-c:a aac -b:a 128k -shortest -shortest_buf_duration 0.25" : L"", segArg);
    wcscat(cmd, tail);
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 1 << 20)) return FALSE;
    SetHandleInformation(wr, HANDLE_FLAG_INHERIT, 0);
    HANDLE lrd, lwr;
    if (!CreatePipe(&lrd, &lwr, &sa, 0)) { CloseHandle(rd); CloseHandle(wr); return FALSE; }
    SetHandleInformation(lrd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = rd; si.hStdOutput = lwr; si.hStdError = lwr;
    LogArg *la = malloc(sizeof(*la));
    if (!la) { CloseHandle(rd); CloseHandle(wr); CloseHandle(lrd); CloseHandle(lwr); return FALSE; }
    la->rd = lrd; la->seg = InterlockedIncrement(&R_segNo);
    R_vStart = 0;
    if (!R_ready) R_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!R_ready || !ResetEvent(R_ready)) { free(la); CloseHandle(rd); CloseHandle(wr); CloseHandle(lrd); CloseHandle(lwr); return FALSE; }
    // ses yakalamayı ffmpeg'den hemen önce başlat (ilk örneğin saat zamanı kaydedilir)
    if (R_hasAudio && !AudStart(R_sys, R_mic, R_micId, wr, R_ready, &R_vStart)) {
        free(la); CloseHandle(rd); CloseHandle(wr); CloseHandle(lrd); CloseHandle(lwr); return FALSE;
    }
    // ffmpeg'i DPI uyumlu başlat: yoksa ölçekli ekranlarda görüntünün bir kısmı kaydedilir
    SetEnvironmentVariableW(L"__COMPAT_LAYER", L"HighDpiAware");
    BOOL okp = StartPiped(cmd, CREATE_NO_WINDOW, g_tools, &si, &R_pi);
    if (!okp) SacKontrol(GetLastError(), 0);
    SetEnvironmentVariableW(L"__COMPAT_LAYER", NULL);
    CloseHandle(lwr);
    if (okp && !R_hasAudio) {
        // Sesli kayıtta program çökerse boru kapanır ve ffmpeg dosyayı bitirir. Sessiz kayıtta bunu fark etmez, ekranı
        // durmadan kaydederdi: programla birlikte kapansın (parça sonraki açılışta kurtarılır).
        static HANDLE group = NULL;
        if (!group && (group = CreateJobObjectW(NULL, NULL))) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {0};
            li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            SetInformationJobObject(group, JobObjectExtendedLimitInformation, &li, sizeof(li));
        }
        if (group) AssignProcessToJobObject(group, R_pi.hProcess);
    }
    if (!okp) { free(la); if (R_hasAudio) AudStop(); CloseHandle(lrd); CloseHandle(rd); CloseHandle(wr); return FALSE; }
    R_logThread = CreateThread(NULL, 0, LogThread, la, 0, NULL);
    if (!R_logThread) {
        free(la);
        TerminateProcess(R_pi.hProcess, 1);
        CloseHandle(rd); CloseHandle(lrd);
        if (R_hasAudio) AudStop();
        CloseHandle(wr); CloseHandle(R_pi.hThread); CloseHandle(R_pi.hProcess);
        memset(&R_pi, 0, sizeof(R_pi)); return FALSE;
    }
    SetPriorityClass(R_pi.hProcess, ABOVE_NORMAL_PRIORITY_CLASS);
    CloseHandle(rd);
    R_in = wr;
    if (!R_bufMode) { R_segCodecs[R_nseg] = R_segCodec; lstrcpynW(R_segs[R_nseg++], seg, MAX_PATH); }
    R_startTick = GetTickCount64();
    return TRUE;
}
// parçanın kapanmasını arka planda bekle: duraklat/devam et anında olur, sonraki parça hemen başlar
static volatile LONG R_pendingEnds = 0;
typedef struct { HANDLE proc, thr, log; } EndJob;
static void EndSync(EndJob *e) {
    if (WaitForSingleObject(e->proc, 20000) != WAIT_OBJECT_0) TerminateProcess(e->proc, 1);   // mkv yarım kalsa da oynatılabilir
    CloseHandle(e->proc); CloseHandle(e->thr);
    if (e->log) { WaitForSingleObject(e->log, 3000); CloseHandle(e->log); }
    InterlockedDecrement(&R_pendingEnds);
}
static DWORD WINAPI EndWait(LPVOID p) {
    EndSync(p);
    free(p);
    return 0;
}
static void EndSegment(void) {
    if (!R_pi.hProcess) return;
    if (R_hasAudio) { AudStop(); CloseHandle(R_in); R_in = NULL; }       // ses bitince -shortest ile ffmpeg kapanır
    else { DWORD wr; WriteFile(R_in, "q", 1, &wr, NULL); CloseHandle(R_in); R_in = NULL; }
    EndJob current = { R_pi.hProcess, R_pi.hThread, R_logThread };
    memset(&R_pi, 0, sizeof(R_pi)); R_logThread = NULL;
    InterlockedIncrement(&R_pendingEnds);
    EndJob *e = malloc(sizeof(*e));
    if (e) *e = current;
    HANDLE worker = e ? CreateThread(NULL, 0, EndWait, e, 0, NULL) : NULL;
    if (worker) CloseHandle(worker);
    else { free(e); EndSync(&current); }
    R_accum += GetTickCount64() - R_startTick;
}
static void SetTitleRec(void) {
    if (R_state == 1 || R_state == 2) {
        ULONGLONG ms = R_accum + (R_state == 1 ? GetTickCount64() - R_startTick : 0);
        wchar_t t[160], tm[32]; FmtTime(ms / 1000.0, tm);
        wsprintfW(t, TR(L"%s %s  —  VideoDownloader"), R_state == 1 ? TR(L"● KAYIT") : TR(L"❚❚ DURAKLATILDI"), tm);
        SetWindowTextW(g_hwnd, t);
    } else SetWindowTextW(g_hwnd, APP_NAME);
}
typedef struct { wchar_t out[MAX_PATH]; BOOL overwrite; } FinJob;
BOOL RecFinalizing(void) { return R_state == 3 || R_bufSaving; }

static BOOL HasRecording(const wchar_t *path) {
    WIN32_FILE_ATTRIBUTE_DATA fa;
    return GetFileAttributesExW(path, GetFileExInfoStandard, &fa) &&
           !(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fa.nFileSizeHigh || fa.nFileSizeLow > 2048);
}

// Never delete a segment when moving it to the recovery location failed.
static BOOL RecoverSegments(const wchar_t *out) {
    wchar_t base[MAX_PATH], alt[MAX_PATH];
    lstrcpynW(base, out, MAX_PATH);
    wchar_t *dot = wcsrchr(base, L'.');
    if (dot && !wcschr(dot, L'\\')) *dot = 0;
    if (!*base || wcslen(base) + 14 >= MAX_PATH) return FALSE;
    BOOL all = TRUE;
    for (int i = 0; i < R_nseg; i++) {
        if (R_nseg == 1) wsprintfW(alt, L"%s.mkv", base);
        else wsprintfW(alt, L"%s (%d).mkv", base, i + 1);
        if (!MoveFileExW(R_segs[i], alt, MOVEFILE_COPY_ALLOWED)) all = FALSE;
        else if (!i) lstrcpynW(R_lastFile, alt, MAX_PATH);
    }
    return all;
}

static void RecordingFailure(void) {
    R_lastFile[0] = 0;
    PostMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(ID_R_NOTMOVED, 0), 0);
}
static void ReadLogTail(wchar_t *out, int cap) {
    wchar_t logp[MAX_PATH]; PathJoin(logp, R_tmpDir, L"ffmpeg_gunluk.txt");
    out[0] = 0;
    HANDLE h = CreateFileW(logp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    char buf[1200]; DWORD rd = 0;
    LARGE_INTEGER sz; GetFileSizeEx(h, &sz);
    if (sz.QuadPart > 1100) { LARGE_INTEGER p; p.QuadPart = sz.QuadPart - 1100; SetFilePointerEx(h, p, NULL, FILE_BEGIN); }
    ReadFile(h, buf, 1100, &rd, NULL); buf[rd] = 0; CloseHandle(h);
    MultiByteToWideChar(CP_UTF8, 0, buf, -1, out, cap);
}
static DWORD WINAPI FinishThread(LPVOID p) {
    FinJob *f = (FinJob *)p;
    static wchar_t cmd[4096];
    for (int w = 0; w < 300 && R_pendingEnds > 0; w++) Sleep(100);   // kapanan parçaları bekle
    if (R_pendingEnds || !f) { free(f); RecordingFailure(); return 1; }
    int k = 0;
    for (int i = 0; i < R_nseg; i++) {
        if (!HasRecording(R_segs[i])) continue;
        if (k != i) lstrcpynW(R_segs[k], R_segs[i], MAX_PATH);
        R_segCodecs[k++] = R_segCodecs[i];
    }
    if (!k) { free(f); R_lastFile[0] = 0; PostMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(ID_R_FAILED, 0), 0); return 1; }
    // 2 KB'tan küçük parçalarda görüntü yoktur (ör. duraklat/devam arasında hemen kapanan parça): atlanmaları kayıp değildir.
    // "partial" yalnızca parçalar kurtarma yerine taşınamadığında (aşağıda) hata sayılır.
    BOOL partial = FALSE;
    R_nseg = k;
    wchar_t dir[MAX_PATH], tmp[MAX_PATH] = L"";
    lstrcpynW(dir, f->out, MAX_PATH);
    wchar_t *leaf = wcsrchr(dir, L'\\');
    if (!leaf || !leaf[1]) goto recover;
    leaf[1] = 0;
    if (!GetTempFileNameW(dir, L"vdr", 0, tmp)) { tmp[0] = 0; goto recover; }
    BOOL allHevc = TRUE, same = TRUE;
    for (int i = 0; i < R_nseg; i++) { if (R_segCodecs[i] != 1) allHevc = FALSE; if (R_segCodecs[i] != R_segCodecs[0]) same = FALSE; }
    const wchar_t *tag = allHevc ? L"-tag:v hvc1 " : L"";   // HEVC'nin Windows/Apple/telefonlarda açılması için
    if (R_nseg == 1) {
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -y -i \"%s\" -c copy %s-movflags +faststart -f mp4 \"%s\"", g_tools, R_segs[0], tag, tmp);
    } else {
        wchar_t list[MAX_PATH]; PathJoin(list, R_tmpDir, L"liste.txt");
        HANDLE h = CreateFileW(list, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) goto recover;
        BOOL ok = TRUE;
        for (int i = 0; i < R_nseg && ok; i++) {
            const wchar_t *name = wcsrchr(R_segs[i], L'\\');
            char line[80]; DWORD wr;
            int n = snprintf(line, sizeof(line), "file '%ls'\n", name ? name + 1 : R_segs[i]);
            ok = n > 0 && n < (int)sizeof(line) && WriteFile(h, line, n, &wr, NULL) && wr == (DWORD)n;
        }
        if (!CloseHandle(h) || !ok) goto recover;
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -y -f concat -safe 0 -i \"%s\" -c copy %s-movflags +faststart -f mp4 \"%s\"", g_tools, list, tag, tmp);
    }
    DWORD code = same ? RunHidden(cmd, g_tools, 10 * 60 * 1000) : 1;   // farklı kodekli parçalar kopyalanarak birleştirilemez
    if ((code != 0 || !HasRecording(tmp)) && R_nseg > 1) {
        // parçalar farklı biçimdeyse (ör. kayıt sırasında yöntem değişti) yeniden kodlayarak birleştir
        wchar_t list[MAX_PATH]; PathJoin(list, R_tmpDir, L"liste.txt");
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -y -f concat -safe 0 -i \"%s\" -c:v libx264 -preset veryfast -crf 20 -pix_fmt yuv420p "
                       L"-c:a aac -b:a 128k -movflags +faststart -f mp4 \"%s\"", g_tools, list, tmp);

        code = RunHidden(cmd, g_tools, 60 * 60 * 1000);
    }
    if (code != 0 || !HasRecording(tmp) ||
        !MoveFileExW(tmp, f->out, MOVEFILE_WRITE_THROUGH | (f->overwrite ? MOVEFILE_REPLACE_EXISTING : 0))) goto recover;
    lstrcpynW(R_lastFile, f->out, MAX_PATH);
    if (!partial) {
        for (int i = 0; i < R_nseg; i++) DeleteFileW(R_segs[i]);
        if (wcsstr(R_tmpDir, L"\\VideoDownloaderKayit")) {   // kayda ait geçici klasör: içi boşalınca kaldır
            wchar_t extra[MAX_PATH];
            PathJoin(extra, R_tmpDir, L"liste.txt"); DeleteFileW(extra);
            PathJoin(extra, R_tmpDir, L"ffmpeg_gunluk.txt"); DeleteFileW(extra);
            RemoveDirectoryW(R_tmpDir);
        }
    }
    goto complete;
recover:
    if (*tmp) DeleteFileW(tmp);
    if (!RecoverSegments(f->out)) partial = TRUE;
complete:
    if (partial) { free(f); RecordingFailure(); return 1; }
    free(f);
    PostMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(ID_R_SAVED, 0), 0);
    return 0;
}
// ---------- yarım kalan kayıtlar ----------
// Kayıt sırasında bilgisayar kapanır ya da program çökerse parçalar %TEMP%\VideoDownloaderKayit<süreç>-<an> klasöründe kalır.
// Sonraki açılışta Kayıtlar klasörüne alınırlar; parça ancak yeni dosya hazır olunca silinir.
static wchar_t R_recovered[MAX_PATH];
static BOOL OwnerAlive(DWORD pid) {
    if (pid == GetCurrentProcessId()) return FALSE;   // bu açılışta henüz kayıt başlamadı: numara yeniden kullanılmış
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return GetLastError() == ERROR_ACCESS_DENIED;
    wchar_t exe[MAX_PATH] = L""; DWORD n = MAX_PATH, code = 0;
    BOOL alive = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    if (alive && QueryFullProcessImageNameW(h, 0, exe, &n)) {
        const wchar_t *leaf = wcsrchr(exe, L'\\');
        CharLowerW(exe); alive = wcsstr(leaf ? leaf : exe, L"videodownloader") != NULL;
    }
    CloseHandle(h);
    return alive;
}
static BOOL RecoverOne(const wchar_t *seg, int part) {
    WIN32_FILE_ATTRIBUTE_DATA fa; FILETIME lt; SYSTEMTIME st;
    if (!GetFileAttributesExW(seg, GetFileExInfoStandard, &fa) || !FileTimeToLocalFileTime(&fa.ftCreationTime, &lt) || !FileTimeToSystemTime(&lt, &st)) return FALSE;
    wchar_t name[MAX_PATH], out[MAX_PATH], tmp[MAX_PATH], cmd[MAX_PATH * 3 + 200];
    wsprintfW(name, TR(L"Kayıt %04d-%02d-%02d %02d.%02d.%02d.mp4"), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    if (wcslen(g_dirR) + wcslen(name) + 12 > MAX_PATH) return FALSE;
    PathJoin(out, g_dirR, name);
    if (part) wsprintfW(wcsrchr(out, L'.'), L" (%d).mp4", part + 1);
    if (FileExists(out) || !GetTempFileNameW(g_dirR, L"vdr", 0, tmp)) return FALSE;
    BOOL ok = FALSE;
    for (int hevc = 1; hevc >= 0 && !ok; hevc--) {   // hvc1 etiketi H.264'te hata verir: o zaman etiketsiz
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -y -i \"%s\" -c copy %s-movflags +faststart -f mp4 \"%s\"", g_tools, seg, hevc ? L"-tag:v hvc1 " : L"", tmp);
        ok = RunHidden(cmd, g_tools, 10 * 60 * 1000) == 0 && HasRecording(tmp);
    }
    if (ok) ok = MoveFileExW(tmp, out, MOVEFILE_WRITE_THROUGH);
    if (!ok) { DeleteFileW(tmp); return FALSE; }
    DeleteFileW(seg);
    lstrcpynW(R_recovered, out, MAX_PATH);
    return TRUE;
}
static DWORD WINAPI RecoverThread(LPVOID p) {
    (void)p;
    VdBackgroundThread(BELOW_NORMAL_PRIORITY_CLASS);
    wchar_t base[MAX_PATH], pat[MAX_PATH]; DWORD len = GetTempPathW(MAX_PATH, base);
    if (!len || len + 64 >= MAX_PATH) return 0;
    PathJoin(pat, base, L"VideoDownloaderKayit*");
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int saved = 0;
    do {
        DWORD pid = wcstoul(fd.cFileName + 20, NULL, 10);   // "VideoDownloaderKayit" 20 harf
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !pid || wcslen(base) + wcslen(fd.cFileName) + 24 > MAX_PATH || OwnerAlive(pid)) continue;
        wchar_t dir[MAX_PATH], f[MAX_PATH], nm[32]; PathJoin(dir, base, fd.cFileName);
        BOOL left = FALSE; SHCreateDirectoryExW(NULL, g_dirR, NULL);
        for (int i = 0; i < R_MAXSEG; i++) {
            wsprintfW(nm, L"parca%02d.mkv", i); PathJoin(f, dir, nm);
            if (!FileExists(f)) continue;
            HANDLE lock = CreateFileW(f, GENERIC_READ | DELETE, 0, NULL, OPEN_EXISTING, 0, NULL);
            if (lock == INVALID_HANDLE_VALUE) { left = TRUE; continue; }   // ffmpeg hâlâ yazıyor: sonraki açılışta
            CloseHandle(lock);
            if (!HasRecording(f)) DeleteFileW(f);
            else if (RecoverOne(f, i)) saved++;
            else left = TRUE;
        }
        if (left) continue;
        PathJoin(f, dir, L"liste.txt"); DeleteFileW(f);
        PathJoin(f, dir, L"ffmpeg_gunluk.txt"); DeleteFileW(f);
        RemoveDirectoryW(dir);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (saved) PostMessageW(g_hwnd, WM_COMMAND, ID_R_RECOVERED, 0);
    return 0;
}
static void TogglePause(void);
static void StopRec(void);
void PanelDestroyExt(void);

// ---------- küçük kontrol paneli (kayıt sırasında; kaydın içinde görünmez) ----------
#define ID_P_PAUSE 680
#define ID_P_STOP  681
#define ID_P_SHOT  682
static HWND P_wnd, P_pause, P_stop;
static int P_blink = 0;
static ULONGLONG RecBytes(void) {
    ULONGLONG s = 0;
    for (int i = 0; i < R_nseg; i++) {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(R_segs[i], GetFileExInfoStandard, &fa)) s += ((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    }
    return s;
}
static LRESULT CALLBACK PanelProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_NCHITTEST: { LRESULT hit = DefWindowProcW(h, m, w, l); return hit == HTCLIENT ? HTCAPTION : hit; }   // her yerden sürüklenebilir
    case WM_ERASEBKGND: return 1;
    case WM_DRAWITEM: DrawButton((DRAWITEMSTRUCT *)l); return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == ID_P_PAUSE) TogglePause();
        else if (LOWORD(w) == ID_P_STOP) StopRec();
        else if (LOWORD(w) == ID_P_SHOT && (R_state==1 || R_state==2)) {
            // Some older desktops replace excluded windows with a black rectangle.
            ShowWindow(h,SW_HIDE); DwmFlush();
            BOOL saved=PhotoQuickShot();
            if (h==P_wnd) {
                ShowWindow(h,SW_SHOWNOACTIVATE);
                if (saved) { SetDlgItemTextW(h,ID_P_SHOT,L"\uE73E"); SetTimer(h,8,1200,NULL); }
            }
        }
        return 0;
    case WM_TIMER:
        if (w==8) { KillTimer(h,8); SetDlgItemTextW(h,ID_P_SHOT,L"\uE722"); }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc0 = BeginPaint(h, &ps);
        RECT cr; GetClientRect(h, &cr);
        HDC dc = CreateCompatibleDC(dc0); HBITMAP bm = CreateCompatibleBitmap(dc0, cr.right, cr.bottom); HGDIOBJ ob = SelectObject(dc, bm);
        FillRectC(dc, &cr, RGB(18, 18, 18));
        RECT bd = cr; HBRUSH b = CreateSolidBrush(R_state == 1 ? C_RED : C_GRAY); FrameRect(dc, &bd, b); DeleteObject(b);
        SetBkMode(dc, TRANSPARENT);
        int cy = cr.bottom / 2, w0 = cr.right;
        if (R_state == 1 && (P_blink & 1) == 0) {
            HBRUSH rb = CreateSolidBrush(C_RED); HPEN rp = CreatePen(PS_SOLID, 1, C_RED);
            HGDIOBJ o1 = SelectObject(dc, rb), o2 = SelectObject(dc, rp);
            Ellipse(dc, S(14), cy - S(7), S(28), cy + S(7));
            SelectObject(dc, o1); SelectObject(dc, o2); DeleteObject(rb); DeleteObject(rp);
        } else if (R_state == 2) {
            RECT a = { S(14), cy - S(7), S(18), cy + S(7) }, c = { S(23), cy - S(7), S(27), cy + S(7) }; FillRectC(dc, &a, C_GRAY); FillRectC(dc, &c, C_GRAY);
        }
        ULONGLONG ms = R_accum + (R_state == 1 ? GetTickCount64() - R_startTick : 0);
        wchar_t tm[32]; FmtTime(ms / 1000.0, tm);
        if (ms < 3600000) { wchar_t t2[32]; int s = (int)(ms / 1000); wsprintfW(t2, L"%02d:%02d", s / 60, s % 60); lstrcpyW(tm, t2); }
        RECT tr = { S(38), S(6), S(180), cy + S(6) };
        SelectObject(dc, g_fBig); SetTextColor(dc, C_WHITE);
        DrawTextW(dc, tm, -1, &tr, DT_LEFT | DT_BOTTOM | DT_SINGLELINE);
        wchar_t sz[32], info[200]; FmtSize(RecBytes(), sz);
        wsprintfW(info, TR(L"%s  ·  %s  ·  F9 bitir"), R_state == 2 ? TR(L"DURAKLATILDI") : TR(L"KAYDEDİLİYOR"), sz);
        RECT ir = { S(38), cy + S(4), w0 - S(292), cr.bottom - S(4) };
        SelectObject(dc, g_fTiny); SetTextColor(dc, R_state == 2 ? C_GRAY : RGB(248, 113, 113));
        DrawTextW(dc, info, -1, &ir, DT_LEFT | DT_TOP | DT_SINGLELINE);
        BitBlt(dc0, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, ob); DeleteObject(bm); DeleteDC(dc);
        EndPaint(h, &ps);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}
static void PanelCreate(void) {
    static BOOL reg = FALSE;
    if (!reg) { WNDCLASSW wc = { 0 }; wc.lpfnWndProc = PanelProc; wc.hInstance = GetModuleHandleW(NULL); wc.lpszClassName = L"VDRecPanel"; wc.hCursor = LoadCursor(NULL, IDC_SIZEALL); RegisterClassW(&wc); reg = TRUE; }
    if (P_wnd) return;
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = S(506), h = S(64);
    P_wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"VDRecPanel", TR(L"VideoDownloader kayıt"), WS_POPUP,
                            wa.right - w - S(24), wa.top + S(24), w, h, NULL, NULL, GetModuleHandleW(NULL), NULL);
    // ekran kaydından hariç tut (Windows 10 2004 ve sonrası); eski sürümlerde siyah kutu yerine en azından görünmesin diye denenir
    if (!SetWindowDisplayAffinity(P_wnd, 0x11 /*WDA_EXCLUDEFROMCAPTURE*/)) SetWindowDisplayAffinity(P_wnd, 1 /*WDA_MONITOR*/);
    int corner = 2; DwmSetWindowAttribute(P_wnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
    HWND shot = CreateWindowW(L"BUTTON",L"\uE722",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
        w-S(288),S(12),S(44),S(40),P_wnd,(HMENU)ID_P_SHOT,NULL,NULL);
    BtnStyle(shot,BST_GRAY,FALSE); AddTip(shot,TR(L"Tüm ekran"));
    P_pause = CreateWindowW(L"BUTTON", TR(L"DURAKLAT"), WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, w - S(236), S(12), S(112), S(40), P_wnd, (HMENU)ID_P_PAUSE, NULL, NULL);
    P_stop = CreateWindowW(L"BUTTON", TR(L"BİTİR"), WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, w - S(116), S(12), S(104), S(40), P_wnd, (HMENU)ID_P_STOP, NULL, NULL);
    AddTip(P_pause, TR(L"Duraklat / sürdür (F10)")); AddTip(P_stop, TR(L"Kaydı bitir (F9)"));
    BtnStyle(P_pause, BST_GRAY, FALSE); BtnStyle(P_stop, BST_RED, FALSE);
    ShowWindow(P_wnd, SW_SHOWNOACTIVATE);
}
void PanelDestroyExt(void) { if (P_wnd) { DestroyWindow(P_wnd); P_wnd = NULL; } }
static void PanelUpdate(void) {
    if (!P_wnd) return;
    P_blink++;
    SetWindowTextW(P_pause, R_state == 2 ? TR(L"DEVAM ET") : TR(L"DURAKLAT"));
    BtnOn(P_pause, R_state == 2);
    InvalidateRect(P_pause, NULL, FALSE);
    InvalidateRect(P_wnd, NULL, FALSE);
}

// ---------- anlık tekrar ----------
// Yöntem denenirken pencere donmuş görünmesin: yalnız çizim ve başka süreçlerin iletileri işlenir (düğmeler çalışmaz).
static void WaitDrawing(HANDLE t, DWORD ms) {
    if (!t) return;
    ULONGLONG end = GetTickCount64() + ms;
    for (;;) {
        ULONGLONG now = GetTickCount64();
        if (now >= end || MsgWaitForMultipleObjects(1, &t, FALSE, (DWORD)(end - now), QS_SENDMESSAGE | QS_PAINT) != WAIT_OBJECT_0 + 1) break;
        MSG m;
        while (WaitForSingleObject(t, 0) != WAIT_OBJECT_0 && PeekMessageW(&m, NULL, 0, 0, PM_REMOVE | PM_QS_SENDMESSAGE | PM_QS_PAINT)) DispatchMessageW(&m);
    }
    CloseHandle(t);
}
static void EnsureMethod(void) {
    if (R_method < 0 && GetSettingInt(L"KayitYontemSurum", 0) == 6) { R_method = GetSettingInt(L"KayitYontem", -1); R_cap = GetSettingInt(L"KayitYakalama", 0); R_codec = GetSettingInt(L"KayitKodek", 0); }
    if (R_method < 0 || R_method > 4) {
        SetStatusText(TR(L"Bu bilgisayar için en akıcı kayıt yöntemi seçiliyor (yalnızca ilk kayıtta, birkaç saniye)..."));
        WaitDrawing(CreateThread(NULL, 0, MethodTest, NULL, 0, NULL), 60000);
        if (R_method < 0) R_method = 4;
        if (R_cap < 0) R_cap = 0;
    }
    if (R_nvenc < 0 && R_method >= 3) WaitDrawing(CreateThread(NULL, 0, NvencTest, NULL, 0, NULL), 15000);
}
// Anlık tekrar yakalaması hemen kapanıyorsa 3 saniyede bir sonsuza dek yeniden başlatma: aralığı aç,
// ikinci denemeden sonra (kayıttaki gibi) klasik yakalamaya geç
static int R_bufFails = 0; static ULONGLONG R_bufNext = 0;
static void BufFailed(void) {
    if (R_bufFails < 6) R_bufFails++;
    R_bufNext = GetTickCount64() + (3000ULL << R_bufFails);
}
static void BufStart(void) {
    if (!R_bufOn || R_bufActive || R_state != 0 || !g_ready || GetTickCount64() < R_bufNext) return;
    if (R_srcType == 1 && (!R_winHwnd || !IsWindow(R_winHwnd))) return;
    EnsureMethod();
    R_quickFails = 0; R_sessGdi = R_bufFails >= 2;
    GetTempPathW(MAX_PATH, R_bufDir); PathJoin(R_bufDir, R_bufDir, L"VideoDownloaderTekrar");
    SHCreateDirectoryExW(NULL, R_bufDir, NULL);
    for (int i = 0; i < BUF_WRAP + 5; i++) { wchar_t f[MAX_PATH], n[16]; wsprintfW(n, L"t%03d.ts", i); PathJoin(f, R_bufDir, n); DeleteFileW(f); }   // programın kendi geçici dosyaları
    lstrcpynW(R_tmpDir, R_bufDir, MAX_PATH);
    R_bufMode = TRUE; R_gopSec = BUF_SEG;
    BOOL ok = StartSegment();
    R_bufMode = FALSE; R_gopSec = 10;
    R_bufActive = ok;
    if (!ok) BufFailed();
    else InvalidateRect(g_hwnd, NULL, FALSE);
}
static void BufStop(void) {
    if (!R_bufActive) return;
    EndSegment();
    R_accum = 0;
    for (int w = 0; w < 50 && R_pendingEnds > 0; w++) Sleep(100);   // ekran kartı ve ses aygıtı serbest kalsın
    R_bufActive = FALSE;
}
static int CmpFt(const void *a, const void *b) { const ULONGLONG *x = (const ULONGLONG *)a, *y = (const ULONGLONG *)b; return x[0] < y[0] ? -1 : x[0] > y[0]; }
static DWORD WINAPI BufSaveThread(LPVOID p) {
    wchar_t *out = (wchar_t *)p;
    ULONGLONG (*fl)[2] = calloc(BUF_WRAP + 5, sizeof(*fl)); int n = 0;   // [0] yazılma zamanı, [1] numara
    if (!fl) { free(out); PostMessageW(g_hwnd, WM_COMMAND, ID_R_REPLAY_FAIL, 0); return 1; }
    for (int i = 0; i < BUF_WRAP + 5; i++) {
        wchar_t f[MAX_PATH], nm[16]; wsprintfW(nm, L"t%03d.ts", i); PathJoin(f, R_bufDir, nm);
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(f, GetFileExInfoStandard, &fa) && (fa.nFileSizeLow > 1024 || fa.nFileSizeHigh)) {
            fl[n][0] = ((ULONGLONG)fa.ftLastWriteTime.dwHighDateTime << 32) | fa.ftLastWriteTime.dwLowDateTime; fl[n][1] = i; n++;
        }
    }
    qsort(fl, n, sizeof(*fl), CmpFt);
    int take = BUF_KEEP / BUF_SEG + 1; if (take > n) take = n;
    wchar_t list[MAX_PATH]; PathJoin(list, R_bufDir, L"liste.txt");
    HANDLE h = CreateFileW(list, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD code = 1;
    if (h != INVALID_HANDLE_VALUE && take > 0) {
        for (int i = n - take; i < n; i++) { char line[64]; int k = snprintf(line, sizeof(line), "file 't%03d.ts'\n", (int)fl[i][1]); DWORD wr; WriteFile(h, line, k, &wr, NULL); }
        CloseHandle(h);
        wchar_t cmd[MAX_PATH * 3 + 200];
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -n -f concat -safe 0 -i \"%s\" -c copy %s-movflags +faststart \"%s\"",
                  g_tools, list, R_segCodec == 1 ? L"-tag:v hvc1 " : L"", out);
        code = RunHidden(cmd, R_bufDir, 60000);
    } else if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    lstrcpynW(R_bufLast, out, MAX_PATH); free(out);
    PostMessageW(g_hwnd, WM_COMMAND, MAKEWPARAM(code == 0 && HasRecording(R_bufLast) ? ID_R_REPLAY_OK : ID_R_REPLAY_FAIL, 0), 0);
    free(fl);
    return 0;
}
static void BufSave(void) {
    if (!R_bufActive) {
        if (!R_bufOn) Msg(NULL, TR(L"Anlık tekrar kapalı.\n\nAçmak için Ekran kaydı sekmesinde \"Anlık tekrar\"ı aç. Sonra oyunda F8'e basınca son 30 saniye kaydedilir."), MB_ICONINFORMATION);
        else { SetStatusText(TR(L"Anlık tekrar kaydedilemedi.")); MessageBeep(MB_ICONHAND); }
        return;
    }
    if (R_bufSaving || GetTickCount64() - R_startTick < 3000) return;
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t *out = (wchar_t *)malloc(MAX_PATH * sizeof(wchar_t)), name[MAX_PATH];
    wsprintfW(name, TR(L"Anlık tekrar %04d-%02d-%02d %02d.%02d.%02d.mp4"), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    SHCreateDirectoryExW(NULL, g_dirR, NULL);
    if (!out || wcslen(g_dirR) + wcslen(name) + 2 > MAX_PATH) {
        free(out); SetStatusText(TR(L"Anlık tekrar kaydedilemedi.")); return;
    }
    PathJoin(out, g_dirR, name);
    R_bufSaving = TRUE;
    HANDLE worker = CreateThread(NULL, 0, BufSaveThread, out, 0, NULL);
    if (worker) CloseHandle(worker);
    else { free(out); R_bufSaving = FALSE; SetStatusText(TR(L"Anlık tekrar kaydedilemedi.")); }
}
void RecBufTick(void) {   // 3 sn'de bir: anlık tekrar açıksa sürsün, çökerse yeniden başlasın
    static BOOL looked = FALSE;
    if (!looked && g_ready && R_state == 0) {
        looked = TRUE;
        HANDLE t = CreateThread(NULL, 0, RecoverThread, NULL, 0, NULL); if (t) CloseHandle(t);
    }
    if (R_bufActive && R_pi.hProcess && WaitForSingleObject(R_pi.hProcess, 0) == WAIT_OBJECT_0) {
        if (GetTickCount64() - R_startTick < 15000) BufFailed(); else R_bufFails = 0;
        BufStop();
    }
    if (!R_bufOn) { R_bufFails = 0; R_bufNext = 0; }
    if (!R_bufActive && R_bufOn && R_state == 0) BufStart();
    else if (R_bufActive && !R_bufOn) BufStop();
}
static void StartRec(void) {
    if (!g_ready) { Msg(NULL, TR(L"Program hâlâ hazırlanıyor, birkaç saniye bekle."), MB_ICONINFORMATION); return; }
    if (R_srcType == 1 && (!R_winHwnd || !IsWindow(R_winHwnd))) { Msg(NULL, TR(L"Seçtiğin pencere artık açık değil. Kaynağı yeniden seç."), MB_ICONINFORMATION); return; }
    BufStop();   // anlık tekrar arka planda sürüyorsa önce onu durdur (ekran kartı ve ses aygıtı kayda geçsin)
    EnsureMethod();
    R_quickFails = 0; R_sessGdi = FALSE;
    DWORD baseLen = GetTempPathW(MAX_PATH, R_tmpDir);
    if (!baseLen || baseLen + 64 >= MAX_PATH) { Msg(NULL, TR(L"Geçici dosya yazılamadı."), MB_ICONWARNING); return; }
    wchar_t sub[64]; wsprintfW(sub, L"VideoDownloaderKayit%u-%u", GetCurrentProcessId(), GetTickCount());
    PathJoin(R_tmpDir, R_tmpDir, sub);
    if (!CreateDirectoryW(R_tmpDir, NULL)) { Msg(NULL, TR(L"Geçici dosya yazılamadı."), MB_ICONWARNING); return; }
    R_nseg = 0; R_accum = 0;
    if (R_min) { ShowWindow(g_hwnd, SW_MINIMIZE); Sleep(300); }
    if (!StartSegment()) {
        ShowWindow(g_hwnd, SW_RESTORE); Msg(NULL, TR(L"Kayıt başlatılamadı."), MB_ICONERROR);
        wchar_t log[1200]; ReadLogTail(log, 1200); HataBildir(L"Kayıt başlatılamadı", log);
        return;
    }
    R_state = 1;
    PanelCreate();
    SetTimer(g_hwnd, TIMER_REC, 500, NULL);
    UpdateLabels(); SetTitleRec();
    SetStatusText(TR(L"Kayıt yapılıyor. Bitirmek için F9'a bas (duraklatmak için F10)."));
}
static void TogglePause(void) {
    if (R_state == 1) { EndSegment(); R_state = 2; SetStatusText(TR(L"Kayıt duraklatıldı. Devam etmek için F10.")); }
    else if (R_state == 2) {
        if (!StartSegment()) { Msg(NULL, TR(L"Kayda devam edilemedi."), MB_ICONERROR); return; }
        R_state = 1; SetStatusText(TR(L"Kayda devam ediliyor."));
    }
    UpdateLabels(); SetTitleRec(); PanelUpdate(); InvalidateRect(g_hwnd, NULL, FALSE);
}
// Both Stop and Exit use the same destination dialog. Cancelling it keeps
// the finished segments available for a retry (F9) or another segment (F10).
static BOOL PauseBeforeSave(FinJob *job, BOOL failed) {
    free(job);
    R_state = 2;
#ifdef VD_TEST
    TestLog(failed ? "REC save error" : "REC save paused");
#endif
    SetTimer(g_hwnd, TIMER_REC, 500, NULL);
    UpdateLabels(); SetTitleRec(); PanelCreate(); PanelUpdate();
    SetStatusText(TR(L"Kayıt duraklatıldı. Kaydetmek için F9, devam etmek için F10."));
    if (failed) Msg(NULL, TR(L"Dosya yazılamadı."), MB_ICONWARNING);
    return FALSE;
}

static BOOL FinishRecording(BOOL exiting) {
    if (R_state != 1 && R_state != 2) return R_state == 0;
    if (R_state == 1) EndSegment();
    KillTimer(g_hwnd, TIMER_REC);
    PanelDestroyExt();
    R_state = 3; UpdateLabels(); SetTitleRec();
    ShowWindow(g_hwnd, SW_RESTORE); SetForegroundWindow(g_hwnd);
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t name[MAX_PATH]; wsprintfW(name, TR(L"Kayıt %04d-%02d-%02d %02d.%02d.%02d.mp4"), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    FinJob *f = (FinJob *)calloc(1, sizeof(FinJob));
    if (!f) return PauseBeforeSave(NULL, TRUE);
    SHCreateDirectoryExW(NULL, g_dirR, NULL);
    if (R_ask) {
        OPENFILENAMEW of; memset(&of, 0, sizeof(of));
        wchar_t file[MAX_PATH]; lstrcpynW(file, name, MAX_PATH);
        of.lStructSize = sizeof(of); of.hwndOwner = g_hwnd; of.lpstrFilter = L"MP4 video\0*.mp4\0\0";
        of.lpstrFile = file; of.nMaxFile = MAX_PATH; of.lpstrInitialDir = g_dirR; of.lpstrDefExt = L"mp4";
        of.lpstrTitle = TR(L"Kaydı nereye kaydedeyim?"); of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (!GetSaveFileNameW(&of)) return PauseBeforeSave(f, CommDlgExtendedError() != 0);
        f->overwrite = FileExists(file);
        lstrcpynW(f->out, file, MAX_PATH);
    } else {
        if (wcslen(g_dirR) + wcslen(name) + 2 > MAX_PATH) return PauseBeforeSave(f, TRUE);
        PathJoin(f->out, g_dirR, name);
    }
    SetStatusText(TR(L"Kayıt dosyası hazırlanıyor..."));
    if (exiting) {
        // Kapanışta dosya ana iş parçacığında hazırlanır; uzun kayıtta bu birkaç saniyeden uzun sürebilir.
        // Pencere bu sırada gizli kalsın: "Yanıt vermiyor" görünmesin ve donma raporu sayılmasın (hata.c gizli pencereyi saymaz).
        // Hazırlanamazsa program açık kalır ve pencere geri gelir; kullanıcı uyarıyı görür.
        ShowWindow(g_hwnd, SW_HIDE);
        if (FinishThread(f) == 0) return TRUE;
        ShowWindow(g_hwnd, SW_RESTORE); SetForegroundWindow(g_hwnd);
        return FALSE;
    }
    HANDLE worker = CreateThread(NULL, 0, FinishThread, f, 0, NULL);
    if (worker) CloseHandle(worker); else FinishThread(f);
    return TRUE;
}

static void StopRec(void) { FinishRecording(FALSE); }

// ---------- arayüz ----------
void RecCreate(HWND h) {
    RecLoad();
    PrimaryMonitor();
    B_start = Btn(h, L"", ID_R_START, 0, 0, 10, 10); BtnStyle(B_start, BST_RED, TRUE);
    B_pause = Btn(h, L"", ID_R_PAUSE, 0, 0, 10, 10); BtnStyle(B_pause, BST_BIGGRAY, TRUE);
    B_stop = Btn(h, TR(L"■  BİTİR"), ID_R_STOP, 0, 0, 10, 10); BtnStyle(B_stop, BST_BIGGRAY, TRUE);
    B_src = Btn(h, L"", ID_R_SRC, 0, 0, 10, 10); BtnStyle(B_src, BST_DROP, FALSE);
    B_fps = Btn(h, L"", ID_R_FPS, 0, 0, 10, 10); BtnStyle(B_fps, BST_DROP, FALSE);
    B_q = Btn(h, L"", ID_R_Q, 0, 0, 10, 10); BtnStyle(B_q, BST_DROP, FALSE);
    B_cur = Btn(h, L"", ID_R_CUR, 0, 0, 10, 10);
    B_sys = Btn(h, L"", ID_R_SYS, 0, 0, 10, 10);
    B_mic = Btn(h, L"", ID_R_MIC, 0, 0, 10, 10);
    B_micdev = Btn(h, L"", ID_R_MICDEV, 0, 0, 10, 10); BtnStyle(B_micdev, BST_DROP, FALSE);
    B_dir = Btn(h, L"", ID_R_DIR, 0, 0, 10, 10); BtnStyle(B_dir, BST_DROP, FALSE);
    B_buf = Btn(h, L"", ID_R_BUF, 0, 0, 10, 10);
    B_min = Btn(h, L"", ID_R_MIN, 0, 0, 10, 10);
    wchar_t shot[120]; swprintf(shot,120,L"%ls  ▾",TR(L"Ekran görüntüsü"));
    B_shot = Btn(h, shot, ID_R_SHOT, 0, 0, 10, 10); BtnStyle(B_shot,BST_GRAY,TRUE);
    B_show = Btn(h, TR(L"KAYITLARI GÖSTER"), ID_R_SHOW, 0, 0, 10, 10); BtnStyle(B_show, BST_GRAY, FALSE);
    AddTip(B_start, TR(L"Kaydı başlat (F9). Kayıt sırasında küçük bir kontrol paneli görünür"));
    AddTip(B_pause, TR(L"Kaydı duraklat / sürdür (F10)"));
    AddTip(B_stop, TR(L"Kaydı bitir ve dosyayı kaydet (F9)"));
    AddTip(B_src, TR(L"Tam ekran, bir monitör, seçilen bölge ya da tek pencere"));
    AddTip(B_fps, TR(L"Saniyedeki kare sayısı: 60 akıcı görüntü, 30 daha küçük dosya"));
    AddTip(B_q, TR(L"Görüntü kalitesi: yüksek kalite daha büyük dosya"));
    AddTip(B_cur, TR(L"Fare imleci videoda görünsün mü"));
    AddTip(B_sys, TR(L"Bilgisayardan çıkan sesi kaydet"));
    AddTip(B_mic, TR(L"Mikrofonu kaydet"));
    AddTip(B_micdev, TR(L"Hangi mikrofonun kullanılacağı"));
    AddTip(B_dir, TR(L"Kayıtların kaydedileceği klasör"));
    AddTip(B_buf, TR(L"F8'e basınca son 30 saniye kaydedilir. Bunun için arka planda sürekli hazır bekler."));
    AddTip(B_min, TR(L"Kayıt başlayınca program simge durumuna küçülsün mü"));
    AddTip(B_show, TR(L"Kayıtları Kitaplık'ta göster"));
    R_bufOn = GetSettingInt(L"KayitTekrar", 0);
    UpdateLabels();
    RegisterHotKey(g_hwnd, HK_START, MOD_NOREPEAT, VK_F9);
    RegisterHotKey(g_hwnd, HK_PAUSE, MOD_NOREPEAT, VK_F10);
    RegisterHotKey(g_hwnd, HK_REPLAY, MOD_NOREPEAT, VK_F8);
    SetTimer(g_hwnd, TIMER_BUF, 3000, NULL);
    RecShow(FALSE);
}
static int colX[3], colW, rowY0;
void RecLayout(int w, int h) {
    (void)h;
    int y = S(66);
    MoveWindow(B_start, S(24), y, S(252), S(44), TRUE);
    MoveWindow(B_pause, S(286), y, S(176), S(44), TRUE);
    MoveWindow(B_stop, S(472), y, S(118), S(44), TRUE);
    MoveWindow(B_shot,w-S(230),y,S(206),S(44),TRUE);
    colW = (w - S(48) - S(32)) / 3;
    for (int i = 0; i < 3; i++) colX[i] = S(24) + i * (colW + S(16));
    rowY0 = S(176);
    int bw = colW - S(32), bx;
    bx = colX[0] + S(16);
    MoveWindow(B_src, bx, rowY0, bw, S(40), TRUE);
    MoveWindow(B_fps, bx, rowY0 + S(50), bw, S(40), TRUE);
    MoveWindow(B_q, bx, rowY0 + S(100), bw, S(40), TRUE);
    MoveWindow(B_cur, bx, rowY0 + S(150), bw, S(40), TRUE);
    bx = colX[1] + S(16);
    MoveWindow(B_sys, bx, rowY0, bw, S(40), TRUE);
    MoveWindow(B_mic, bx, rowY0 + S(50), bw, S(40), TRUE);
    MoveWindow(B_micdev, bx, rowY0 + S(100), bw, S(40), TRUE);
    bx = colX[2] + S(16);
    MoveWindow(B_dir, bx, rowY0, bw, S(40), TRUE);
    MoveWindow(B_min, bx, rowY0 + S(50), bw, S(40), TRUE);
    MoveWindow(B_buf, bx, rowY0 + S(100), bw, S(40), TRUE);
    MoveWindow(B_show, bx, rowY0 + S(150), bw, S(40), TRUE);
}
void RecPaint(HDC dc, int w, int h) {
    // süre göstergesi
    wchar_t tm[32] = L"00:00";
    if (R_state == 1 || R_state == 2) { ULONGLONG ms = R_accum + (R_state == 1 ? GetTickCount64() - R_startTick : 0); FmtTime(ms / 1000.0, tm); }
    RECT tr = { S(600), S(62), w - S(232), S(114) };
    if (R_state == 1) { RECT dot = { tr.left, S(80), tr.left + S(16), S(96) }; HBRUSH b = CreateSolidBrush(C_RED); HGDIOBJ o = SelectObject(dc, b); HPEN p = CreatePen(PS_SOLID, 1, C_RED); HGDIOBJ op = SelectObject(dc, p);
        Ellipse(dc, dot.left, dot.top, dot.right, dot.bottom); SelectObject(dc, o); SelectObject(dc, op); DeleteObject(b); DeleteObject(p); }
    RECT tt = tr; tt.left += S(26);
    SelectObject(dc, g_fTitle); SetTextColor(dc, R_state == 1 ? C_WHITE : C_GRAY); SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, tm, -1, &tt, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    // sütun kartları
    static const wchar_t *T[3] = { L"GÖRÜNTÜ", L"SES", L"KAYIT" };
    for (int i = 0; i < 3; i++) {
        RECT card = { colX[i], S(134), colX[i] + colW, rowY0 + S(206) };
        FillRound(dc, &card, C_PANEL, S(14));
        TextAt(dc, colX[i] + S(16), S(146), TR(T[i]), g_fNorm, C_GRAY);
    }
    wchar_t enc[200];
    static const wchar_t *MN[5] = { L"Intel Quick Sync (akıcı 60 FPS)", L"NVIDIA NVENC (akıcı 60 FPS)", L"AMD (akıcı 60 FPS)",
                                    L"ekran kartıyla yakalama", L"klasik (GDI)" };
    if (R_method < 0 && GetSettingInt(L"KayitYontemSurum", 0) == 6) { R_method = GetSettingInt(L"KayitYontem", -1); R_cap = GetSettingInt(L"KayitYakalama", 0); R_codec = GetSettingInt(L"KayitKodek", 0); }
    int mm = (R_srcType == 1 && R_cap != 1) ? 4 : R_method;
    if (mm < 0 || mm > 4) wsprintfW(enc, TR(L"Kayıt yöntemi: ilk kayıtta bu bilgisayara göre seçilir"));
    else if (mm == 4) wsprintfW(enc, TR(L"Kayıt yöntemi: klasik (GDI)%s"), R_nvenc == 1 ? TR(L" + NVIDIA kodlama") : L" + x264");
    else {
        static const wchar_t *CN[3] = { L"H.264", L"HEVC", L"AV1" };
        int cd = (R_bicim == 1 || R_codec < 0 || (mm == 3 && R_nvenc != 1)) ? 0 : R_codec;
        wsprintfW(enc, TR(L"Kayıt yöntemi: %s + %s, %s"), R_cap == 1 ? TR(L"Windows Graphics Capture") : TR(L"Masaüstü Çoğaltma"),
                  mm == 3 ? (R_nvenc == 1 ? TR(L"NVIDIA kodlama") : L"x264") : TR(MN[mm]), CN[cd]);
    }
    TextAt(dc, colX[1] + S(16), rowY0 + S(150), TR(L"İkisi birden açıksa sesler karıştırılır."), g_fTiny, C_GRAY);
    // kısayollar
    static const wchar_t *KEY[3] = { L"F9", L"F10", L"F8" };
    const wchar_t *what[3] = { TR(L"Kaydı başlat / bitir"), TR(L"Duraklat / devam et"), TR(L"Son 30 saniyeyi kaydet") };
    int x = S(24), y = rowY0 + S(226);
    for (int i = 0; i < 3; i++) {
        SIZE z; SelectObject(dc, g_fSmall); GetTextExtentPoint32W(dc, what[i], (int)wcslen(what[i]), &z);
        if (x > S(24) && x + S(48) + z.cx > w - S(24)) { x = S(24); y += S(34); }
        RECT k = { x, y, x + S(40), y + S(26) }; FillRound(dc, &k, C_PANEL2, S(6));
        SetTextColor(dc, C_WHITE); DrawTextW(dc, KEY[i], -1, &k, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        RECT l = { k.right + S(8), y, w - S(24), y + S(26) };
        SetTextColor(dc, C_GRAY); DrawTextW(dc, what[i], -1, &l, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        x = l.left + z.cx + S(28);
    }
    RECT tip = { S(24), y + S(40), w - S(24), h - S(40) };
    SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY);
    tip.top += DrawTextW(dc, TR(L"Kısayollar oyun içindeyken ve program küçültülmüşken de çalışır."), -1, &tip, DT_LEFT | DT_WORDBREAK) + S(6);
    DrawTextW(dc, enc, -1, &tip, DT_LEFT | DT_WORDBREAK);   // kayıt yöntemi: kart dar kaldığı için kartların altında
}
void RecShow(BOOL show) {
    HWND all[] = { B_start, B_pause, B_stop, B_src, B_fps, B_q, B_cur, B_sys, B_mic, B_micdev, B_dir, B_buf, B_min, B_show, B_shot };
    for (int i = 0; i < ARRAYSIZE(all); i++) ShowWindow(all[i], show ? SW_SHOW : SW_HIDE);
    if (show) UpdateLabels();
    if (show && R_nvenc < 0 && g_ready) { HANDLE t = CreateThread(NULL, 0, NvencTest, NULL, 0, NULL); if (t) CloseHandle(t); }
}
int RecOption(int what) {
    int v[] = { R_bicim == 1, R_after, R_bufOn, R_ask, R_min };
    return v[what];
}
static void CALLBACK BufApply(HWND h, UINT m, UINT_PTR id, DWORD t) {
    (void)m; (void)t; KillTimer(h, id); RecBufTick();
    SetStatusText(R_bufOn ? TR(L"Anlık tekrar açık: oyunda F8'e basınca son 30 saniye Kayıtlar klasörüne kaydedilir.") : TR(L"Anlık tekrar kapatıldı."));
}
void RecOptionSet(int what, int v) {
    switch (what) {
    case RO_H264: R_bicim = v; SaveSettingInt(L"KayitBicim", v); break;
    case RO_SHRINK: R_after = v; SaveSettingInt(L"KayitSonraKucult", v); break;
    case RO_ASK: R_ask = v; SaveSettingInt(L"KayitSor", v); break;
    case RO_MINIMIZE: R_min = v; SaveSettingInt(L"KayitKucult", v); break;
    case RO_REPLAY:
        R_bufOn = v; SaveSettingInt(L"KayitTekrar", v);
        SetTimer(NULL, 0, 60, BufApply);   // önce anahtar yeni haliyle çizilsin: ilk açılışta kayıt yöntemi birkaç saniye denenir
        break;
    }
    UpdateLabels(); InvalidateRect(g_hwnd, NULL, FALSE);
}
BOOL RecCommand(int id) {
    HMENU m; int c; RECT br;
    switch (id) {
    case ID_R_START: if (R_state == 0) StartRec(); else if (R_state != 3) StopRec(); return TRUE;
    case ID_R_PAUSE: TogglePause(); return TRUE;
    case ID_R_STOP: StopRec(); return TRUE;
    case ID_R_SRC: SourceMenu(); return TRUE;
    case ID_R_FPS:
        m = CreatePopupMenu();
        { int f[5] = { 15, 24, 30, 60, 120 }; for (int i = 0; i < 5; i++) { wchar_t t[16]; wsprintfW(t, TR(L"%d FPS"), f[i]); AppendMenuW(m, MF_STRING | (R_fps == f[i] ? MF_CHECKED : 0), f[i], t); } }
        GetWindowRect(B_fps, &br); c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL); DestroyMenu(m);
        if (c) { R_fps = c; SaveSettingInt(L"KayitFPS", c); UpdateLabels(); }
        return TRUE;
    case ID_R_Q:
        m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (R_q == 0 ? MF_CHECKED : 0), 1, TR(L"Düşük – en küçük dosya (720p'ye küçültür)"));
        AppendMenuW(m, MF_STRING | (R_q == 1 ? MF_CHECKED : 0), 2, TR(L"Orta – önerilen (iyi görüntü, küçük dosya)"));
        AppendMenuW(m, MF_STRING | (R_q == 2 ? MF_CHECKED : 0), 3, TR(L"Yüksek – net görüntü (daha büyük dosya)"));
        AppendMenuW(m, MF_STRING | (R_q == 3 ? MF_CHECKED : 0), 4, TR(L"Çok yüksek – orijinale en yakın, hızlı sahnelerde bile bulanıklaşmaz (büyük dosya)"));
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        AppendMenuW(m, MF_STRING, 10, TR(L"Kayıt ayarları"));
        GetWindowRect(B_q, &br); c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL); DestroyMenu(m);
        if (c >= 1 && c <= 4) { R_q = c - 1; SaveSettingInt(L"KayitKalite", R_q); UpdateLabels(); }
        else if (c == 10) { SettingsOpen(SET_RECORD); ShowSectionExt(SEC_SETTINGS); }
        return TRUE;
    case ID_R_CUR: R_cursor = !R_cursor; SaveSettingInt(L"KayitImlec", R_cursor); UpdateLabels(); return TRUE;
    case ID_R_SYS: R_sys = !R_sys; SaveSettingInt(L"KayitSistemSesi", R_sys); UpdateLabels(); return TRUE;
    case ID_R_MIC: R_mic = !R_mic; SaveSettingInt(L"KayitMikrofon", R_mic); UpdateLabels(); return TRUE;
    case ID_R_MICDEV: MicMenu(); return TRUE;
    case ID_R_BUF: RecOptionSet(RO_REPLAY, !R_bufOn); return TRUE;
    case ID_R_MIN: RecOptionSet(RO_MINIMIZE, !R_min); return TRUE;
    case ID_R_DIR: {
        m = CreatePopupMenu();
        wchar_t cur[MAX_PATH * 2 + 40]; wsprintfW(cur, TR(L"Şu an: %s"), MenuEsc(g_dirR));
        AppendMenuW(m, MF_STRING | MF_GRAYED, 9, cur);
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        AppendMenuW(m, MF_STRING, 1, TR(L"Klasörü aç"));
        AppendMenuW(m, MF_STRING, 2, TR(L"Başka bir klasör seç..."));
        AppendMenuW(m, MF_STRING, 3, TR(L"Varsayılana dön (Videolar\\VideoDownloader\\Kayıtlar)"));
        GetWindowRect(B_dir, &br); c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL); DestroyMenu(m);
        wchar_t d[MAX_PATH];
        if (c == 1) { SHCreateDirectoryExW(NULL, g_dirR, NULL); ShellExecuteW(g_hwnd, L"open", g_dirR, NULL, NULL, SW_SHOWNORMAL); }
        else if (c == 2 && ChooseFolder(NULL, TR(L"Ekran kayıtlarının kaydedileceği klasörü seç:"), d)) { SaveSetting(L"KayitKlasoru", d); ApplySettings(); LibWatchStart(); UpdateLabels(); }
        else if (c == 3) { SaveSetting(L"KayitKlasoru", L""); ApplySettings(); LibWatchStart(); UpdateLabels(); }
        return TRUE;
    }
    case ID_R_SHOT: PictureMenu(B_shot); return TRUE;
    case ID_R_SHOW: ShowSectionExt(0); LibSelectTab(4); return TRUE;
    case ID_R_FAILED: {   // kayıt başarısız
        R_state = 0; UpdateLabels(); SetTitleRec();
        wchar_t log[1200]; ReadLogTail(log, 1200);
        wchar_t m[1600]; wsprintfW(m, TR(L"Kayıt oluşturulamadı.\n\nAyrıntı:\n%.1100s"), log[0] ? log : TR(L"(bilgi yok)"));
        SetStatusText(TR(L"Kayıt oluşturulamadı."));
        Msg(NULL, m, MB_ICONERROR);
        HataBildir(L"Kayıt oluşturulamadı", log);
        return TRUE;
    }
    case ID_R_REPLAY_OK: case ID_R_REPLAY_FAIL: {   // anlık tekrar kaydedildi / kaydedilemedi
        R_bufSaving = FALSE;
        wchar_t *out = R_bufLast, st[MAX_PATH + 80];
        if (id == ID_R_REPLAY_OK) { wsprintfW(st, TR(L"Son %d saniye kaydedildi: %s"), BUF_KEEP, out); MessageBeep(MB_ICONASTERISK); LibRefresh(); }
        else lstrcpyW(st, TR(L"Anlık tekrar kaydedilemedi."));
        SetStatusText(st);
        return TRUE;
    }
    case ID_R_NOTMOVED: {
        R_state = 0; UpdateLabels(); SetTitleRec(); LibRefresh();
        wchar_t text[MAX_PATH + 128];
        wsprintfW(text, L"%s\n%s", TR(L"Dosya yazılamadı."), R_tmpDir);
        SetStatusText(text);
        Msg(NULL, text, MB_ICONWARNING);
        return TRUE;
    }
    case ID_R_RECOVERED: {   // önceki oturumda yarım kalan kayıt
        wchar_t st[MAX_PATH + 80]; wsprintfW(st, TR(L"Yarım kalan ekran kaydı kurtarıldı: %s"), R_recovered);
        if (R_state == 0) SetStatusText(st);
#ifdef VD_TEST
        TestLog("REC recovered");
#endif
        LibRefresh();
        return TRUE;
    }
    case ID_R_SAVED: {   // kayıt dosyası hazır
        R_state = 0; UpdateLabels(); SetTitleRec();
        wchar_t st[MAX_PATH + 64]; wsprintfW(st, TR(L"Kayıt kaydedildi: %s"), R_lastFile);
        SetStatusText(st);
        if (R_after && R_bicim == 0 && R_q < 3 && R_lastFile[0]) ShrinkAdd(R_lastFile, 2);
        InvalidateRect(g_hwnd, NULL, FALSE);
        LibRefresh();
        return TRUE;
    }
    }
    return FALSE;
}
#ifdef VD_TEST
void RecTestAsk(int ask) { R_ask = ask; }
void RecTestAudio(int sys, int mic) { R_sys = sys; R_mic = mic; }
void RecTestBuf(int on) { R_bufOn = on; RecBufTick(); }
void RecTestKill(void) { if (R_pi.hProcess) TerminateProcess(R_pi.hProcess, 1); }   // kaynağın kopmasını taklit eder
#endif
void RecOnHotkey(int id) {
    if (id == HK_START) { if (R_state == 0) StartRec(); else if (R_state != 3) StopRec(); }
    else if (id == HK_PAUSE) TogglePause();
    else if (id == HK_REPLAY) BufSave();
}
static void FinishAfterCrash(void) {
    KillTimer(g_hwnd, TIMER_REC);
    R_state = 3; UpdateLabels();
    ShowWindow(g_hwnd, SW_RESTORE); SetForegroundWindow(g_hwnd);
    FinJob *f = (FinJob *)calloc(1, sizeof(FinJob));
    if (!f) { RecordingFailure(); return; }
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t name[MAX_PATH]; wsprintfW(name, TR(L"Kayıt %04d-%02d-%02d %02d.%02d.%02d.mp4"), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    SHCreateDirectoryExW(NULL, g_dirR, NULL);
    if (wcslen(g_dirR) + wcslen(name) + 2 > MAX_PATH) { free(f); RecordingFailure(); return; }
    PathJoin(f->out, g_dirR, name);
    PanelDestroyExt();
    HANDLE worker = CreateThread(NULL, 0, FinishThread, f, 0, NULL);
    if (worker) CloseHandle(worker); else FinishThread(f);
}
void RecOnTimer(void) {
    if (R_state == 1) SetThreadExecutionState(ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);   // fareye dokunulmasa da ekran kapanmasın
    SetTitleRec();
    PanelUpdate();
    if (R_state == 1 && R_pi.hProcess && WaitForSingleObject(R_pi.hProcess, 0) == WAIT_OBJECT_0) {
        // ffmpeg beklenmedik şekilde kapandı (örn. oyun tam ekrana geçti, çözünürlük ya da HDR değişti, pencere kapandı)
        if (R_hasAudio) { AudStop(); }
        if (R_in) { CloseHandle(R_in); R_in = NULL; }
        { DWORD ec = 0; GetExitCodeProcess(R_pi.hProcess, &ec); SacKontrol(0, ec); }
        CloseHandle(R_pi.hProcess); CloseHandle(R_pi.hThread); memset(&R_pi, 0, sizeof(R_pi));
        if (R_logThread) { WaitForSingleObject(R_logThread, 2000); CloseHandle(R_logThread); R_logThread = NULL; }
        ULONGLONG life = GetTickCount64() - R_startTick;
        WIN32_FILE_ATTRIBUTE_DATA fa;
        BOOL empty = R_nseg > 0 && (!GetFileAttributesExW(R_segs[R_nseg - 1], GetFileExInfoStandard, &fa) || (fa.nFileSizeLow < 4096 && !fa.nFileSizeHigh));
        if (empty && R_nseg > 0) { DeleteFileW(R_segs[R_nseg - 1]); R_nseg--; }
        else R_accum += life;
        // seçilen pencere kapandıysa kayıt normal biçimde biter
        if (R_srcType == 1 && (!R_winHwnd || !IsWindow(R_winHwnd))) { FinishAfterCrash(); return; }
        if (empty && life < 8000 && !R_quickFails && R_nseg == 0) {
            // ilk parça hiç başlamadı: bu bilgisayarda bu yöntem çalışmıyor, bir sonrakine geç (ayara kaydedilir)
            if (R_segCodec > 0) { R_codec = 0; SaveSettingInt(L"KayitKodek", 0); }   // önce kodeği H.264'e düşür
            else if (R_segGfx) { R_cap = 0; SaveSettingInt(L"KayitYakalama", 0); }
            else if (R_segMeth <= 2) { R_method = R_segMeth + 1; SaveSettingInt(L"KayitYontem", R_method); }
            else if (R_segMeth == 3) { if (R_segNv) R_nvenc = 0; else { R_method = 4; SaveSettingInt(L"KayitYontem", 4); } }
            else if (R_segNv) R_nvenc = 0;
            else { FinishAfterCrash(); return; }
            if (StartSegment()) { SetStatusText(TR(L"Bu kayıt yöntemi desteklenmedi; başka bir yöntemle kaydediliyor.")); return; }
            FinishAfterCrash(); return;
        }
        // kayıt bir süre çalıştıktan sonra koptu: kaldığı yerden yeni bir parçayla sürdür
        if (life < 5000) R_quickFails++; else R_quickFails = 0;
        if (R_quickFails >= 3 && !R_sessGdi && R_segMeth <= 3) {
            // ekran kartıyla yakalama art arda tutunamıyor (örn. özel tam ekran oyun): bu kayıt için klasik yönteme geç
            R_sessGdi = TRUE; R_quickFails = 0;
        }
        if (R_quickFails < 6 && StartSegment()) {
            SetStatusText(R_sessGdi ? TR(L"Ekran kartıyla yakalama koptu; kayıt klasik yöntemle sürüyor. (Oyunu \"kenarlıksız pencere\" moduna almak en iyi sonucu verir.)")
                                    : TR(L"Görüntü kaynağı değişti (ör. oyun tam ekrana geçti); kayıt kaldığı yerden sürüyor."));
            return;
        }
        FinishAfterCrash();
        return;
    }
    RECT r = { S(700), S(60), 4000, S(118) };
    InvalidateRect(g_hwnd, &r, FALSE);
}
BOOL RecBusy(void) { return R_state != 0; }
BOOL RecStopForExit(void) {
    BufStop();
    return FinishRecording(TRUE);
}
