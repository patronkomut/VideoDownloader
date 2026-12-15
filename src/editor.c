// VideoDownloader - video editörü (v3, profesyonel)
// İzler (yukarıdan aşağı): YAZI, KATMAN (resim içinde resim / logo), VİDEO (ana kurgu, geçişlerle), MÜZİK
// Klip: hız, ters oynatma, döndür/aynala, sığdırma (siyah kenar / bulanık arka plan / doldur), yakınlaştır + kaydır,
//       yavaş yakınlaşma (Ken Burns), renk filtreleri, parlaklık/kontrast/doygunluk/sıcaklık, keskinlik, bulanıklık, vinyet,
//       ses seviyesi, ses iyileştirme (gürültü azaltma), sesi ayrı parçaya alma, belir/kaybol, 13 çeşit geçiş, kare dondurma
// Proje: görüntü oranı (16:9, 9:16, 1:1, 4:5, 21:9), ses seviyesi eşitleme (YouTube standardı), konuşmada müziği kısma
// Zaman çizelgesi: film şeridi küçük resimleri, ses dalga biçimi, işaretler, yapışma, kopyala/yapıştır
// Önizleme: libmpv; klip efektleri dışa aktarmayla aynı libavfilter zinciriyle (on_load kancası), katman ayrı mpv ile
#include "common.h"
#include "ui.h"
#include <commdlg.h>

enum { ID_E_ADDV = 700, ID_E_ADDM, ID_E_ADDT, ID_E_ADDO, ID_E_PLAY, ID_E_SPLIT, ID_E_DEL, ID_E_UNDO, ID_E_REDO, ID_E_ZIN, ID_E_ZOUT,
       ID_E_SNAP, ID_E_PROJ, ID_E_EXPORT, NBTN_E = 14, ID_E_TL = 790 };
enum { ID_PT0 = 800, ID_PE0 = 820, ID_PB0 = 840, ID_PTEXT = 860 };
#define TIMER_ED 9
#define MAXV 256
#define MAXA 64
#define MAXT 300
#define MAXO 32
#define MAXMK 64
#define MAXM 300
#define STRIP_W 96
#define STRIP_H 54
#define STRIP_MAX 60
#define PEAKS_PER_SEC 50

typedef struct {
    wchar_t path[MAX_PATH]; wchar_t name[128]; double dur, fps; int w, h, hasAudio, isImage;
    HBITMAP strip; int stripN; double stripStep;       // film şeridi (arka planda üretilir)
    unsigned char *peaks; int npeaks;                  // ses dalga biçimi (saniyede 50 tepe)
    int analyzing;
} Media;
// anahtar kare: t = klibin zaman çizelgesindeki başlangıcından itibaren saniye, v = ayarın paneldeki değeri
typedef struct { int key; float t, v; } KF;
#define MAXKF 16
typedef struct {
    int m; double in, out, vol, speed, tdur;
    int mute, rot, flip, bri, con, sat, fin, fout, trans;
    int fit, filter, sharp, blur, vign, temp, zoom, panx, pany, kb, rev, denoise;
    int zoom2, panx2, pany2, ease;   // kb==3: anahtar kare animasyonu (başlangıç = zoom/panx/pany, bitiş = zoom2/...)
    KF kf[MAXKF]; int nkf;           // ayar başına anahtar kareler (parlaklık, ses, ...)
    int fx[4], fxa[4];               // efekt tarayıcısından eklenen efektler (FX[] sırası, 0 = yok) ve yoğunlukları (0-100)
} VClip;
typedef struct { int m; double in, out, start, vol; int fin, fout, trk; } AClip;   // trk: iz numarası (0 = ilk müzik izi)
typedef struct { wchar_t text[256]; double start, dur; int size, color, pos, box, font, anim, trk; } TClip;
typedef struct { int m; double in, out, start, vol; int x, y, scale, op, fin, fout, key, ksim, trk; KF kf[MAXKF]; int nkf; } OClip;   // key: 0 yok, 1 yeşil ekran, 2 mavi ekran
typedef struct {
    VClip v[MAXV]; int nv; AClip a[MAXA]; int na; TClip t[MAXT]; int nt; OClip o[MAXO]; int no;
    double mk[MAXMK]; int nmk;
    int aspect, loud, duck;
} TL;

enum { K_VOL = 1, K_MUTE, K_DENOISE, K_DETACH, K_SPEED, K_REV, K_IMGDUR, K_ROT, K_FLIP, K_FIT, K_ZOOM, K_PANX, K_PANY, K_KB,
       K_FILTER, K_BRI, K_CON, K_SAT, K_TEMP, K_SHARP, K_BLUR, K_VIGN, K_RESETCOL, K_FIN, K_FOUT, K_TRANS, K_TDUR, K_FREEZE,
       K_AVOL, K_ASTART, K_AFIN, K_AFOUT,
       K_TEXT, K_TSTART, K_TDURT, K_TANIM, K_TFONT, K_TSIZE, K_TCOLOR, K_TPOS, K_TBOX,
       K_OSTART, K_ODUR, K_OX, K_OY, K_OSCALE, K_OOP, K_OVOL, K_OFIN, K_OFOUT, K_ZOOM2, K_PANX2, K_PANY2, K_EASE, K_OKEY, K_OKSIM, K_FX0, K_FX1, K_FX2, K_FX3, K_FXADD };
static Media M[MAXM]; static int nM = 0;
static TL T;
static TL *U = NULL; static int nU = 0;
static TL *Rd = NULL; static int nRd = 0;
#define MAXUNDO 40
static int selType = 0, selIdx = -1;         // 1 video, 2 müzik, 3 yazı, 4 katman
static double playhead = 0, pxps = 40, scrollT = 0;
static HWND E_tl, E_video, E_ovw, E_props, E_b[NBTN_E];
static mpv_handle *E_mpv = NULL, *E_mus = NULL, *E_ovm = NULL;
static int E_playing = 0, E_plpos = -1, E_curMus = -1, E_curOv = -1, E_snap = 1, E_quality = 1, E_overlayOn = 0;
static double E_pendingLocal = -1, E_time = 0; static int E_loadPending = 0;
static BOOL E_previewDirty = TRUE, E_visible = FALSE;
static RECT E_videoR, E_propR, E_areaR;
static int E_PW = 960, E_PH = 540;           // önizleme kare boyutu
static volatile int E_exporting = 0, E_expPct = 0;
static volatile LONG E_expCancel = FALSE;
static HANDLE E_expProc = NULL;
static wchar_t E_expOut[MAX_PATH], E_proj[MAX_PATH], E_projFile[MAX_PATH], E_cache[MAX_PATH];
static HANDLE E_sem = NULL;

static const wchar_t *COLNAME[6] = { L"Beyaz", L"Sarı", L"Kırmızı", L"Yeşil", L"Mavi", L"Siyah" };
static const unsigned COLRGB[6] = { 0xFFFFFF, 0xFFE14D, 0xEF4444, 0x22C55E, 0x3B82F6, 0x000000 };
static const wchar_t *POS9[9] = { L"Sol üst", L"Üst orta", L"Sağ üst", L"Sol orta", L"Tam orta", L"Sağ orta", L"Sol alt", L"Alt orta", L"Sağ alt" };
#define NTRANS 14
static const wchar_t *TRNAME[NTRANS] = { L"Yok", L"Çapraz geçiş", L"Siyaha geçiş", L"Beyaza geçiş", L"Erime", L"Sola sil", L"Sağa sil",
                                         L"Sola kaydır", L"Sağa kaydır", L"Yukarı kaydır", L"Daire açılım", L"Yakınlaşma", L"Dairesel sil", L"Yumuşak sola" };
static const char *TRFF[NTRANS] = { "", "fade", "fadeblack", "fadewhite", "dissolve", "wipeleft", "wiperight",
                                    "slideleft", "slideright", "slideup", "circleopen", "zoomin", "radial", "smoothleft" };
#define NFILT 10
static const wchar_t *FILTNAME[NFILT] = { L"Yok", L"Siyah-beyaz", L"Sepya", L"Sinematik", L"Canlı", L"Vintage", L"Sıcak", L"Soğuk", L"Dramatik", L"Çapraz işlem" };
static const char *FILTFF[NFILT] = { "", "hue=s=0", "colorchannelmixer=.393:.769:.189:0:.349:.686:.168:0:.272:.534:.131",
    "eq=contrast=1.08:saturation=0.85,colorbalance=rs=-0.06:bs=0.08:rh=0.08:bh=-0.06", "eq=saturation=1.4:contrast=1.05",
    "curves=preset=vintage", "colortemperature=temperature=4500", "colortemperature=temperature=9000",
    "curves=preset=strong_contrast,eq=saturation=0.8", "curves=preset=cross_process" };
#define NFONT 8
static const wchar_t *FONTNAME[NFONT] = { L"Arial (kalın)", L"Segoe UI", L"Impact", L"Georgia", L"Verdana (kalın)", L"Times (kalın)", L"Comic Sans", L"Consolas" };
static const wchar_t *FONTFILE[NFONT] = { L"arialbd.ttf", L"seguisb.ttf", L"impact.ttf", L"georgia.ttf", L"verdanab.ttf", L"timesbd.ttf", L"comicbd.ttf", L"consola.ttf" };
static const char *FONTASS[NFONT] = { "Arial", "Segoe UI Semibold", "Impact", "Georgia", "Verdana", "Times New Roman", "Comic Sans MS", "Consolas" };
static const int FONTBOLD[NFONT] = { 1, 0, 0, 0, 1, 1, 1, 0 };
static const wchar_t *ASPNAME[6] = { L"Otomatik (ilk klibe göre)", L"16:9 yatay (YouTube)", L"9:16 dikey (Reels, TikTok, Shorts)", L"1:1 kare", L"4:5 (Instagram gönderisi)", L"21:9 sinema" };
static const wchar_t *FITNAME[3] = { L"Sığdır (siyah kenar)", L"Bulanık arka plan", L"Doldur (kenarları kırp)" };
static const wchar_t *KEYNAME[3] = { L"Kapalı", L"Yeşil ekran", L"Mavi ekran" };
static const wchar_t *KBNAME[4] = { L"Yok", L"Yakınlaş", L"Uzaklaş", L"Özel: başlangıçtan bitişe (anahtar kare)" };
static const wchar_t *ROTNAME[4] = { L"0°", L"90°", L"180°", L"270°" };
static const wchar_t *ANIMNAME[3] = { L"Yok", L"Belirerek", L"Aşağıdan kayarak" };

static void UpdateProps(void);
static void SeekTo(double t);
static void EdOpenInPro(void);
static void Relayout(void);
static BOOL WriteMltFull(const wchar_t *file);
static double ProjFps(void);
void EdEngineReady(void);
static int MW_short = 1080;          // MLT profil kısa kenarı (dışa aktarmada değişir)
static int E_eng = 0;                 // 1: önizleme MLT motoruyla (Shotcut motoru) yapılıyor
static wchar_t E_engFile[MAX_PATH];

// ---------- zaman hesapları ----------
static double VEff(int i) { const VClip *c = &T.v[i]; double d = c->out - c->in; return M[c->m].isImage ? d : d / (c->speed > 0 ? c->speed : 1); }
static double Ov(int i) {
    if (i < 0 || i >= T.nv - 1 || !T.v[i].trans) return 0;
    double d = T.v[i].tdur, a = VEff(i) / 2, b = VEff(i + 1) / 2;
    if (d > a) d = a; if (d > b) d = b; if (d < 0.1) d = 0.1;
    return d;
}
static double VStart(int i) { double s = 0; for (int k = 0; k < i; k++) s += VEff(k) - Ov(k); return s; }
static double TotalDur(void) { return T.nv ? VStart(T.nv - 1) + VEff(T.nv - 1) : 0; }
static double SpStart(int t, int j) { return t == 2 ? T.a[j].start : t == 3 ? T.t[j].start : T.o[j].start; }
static double SpDur(int t, int j) { return t == 2 ? T.a[j].out - T.a[j].in : t == 3 ? T.t[j].dur : T.o[j].out - T.o[j].in; }
// ---------- çoklu iz ----------
// Yazı, katman ve müzik birden çok ize yerleşebilir. Üstteki katman izi videoda da üstte görünür.
#define MAXTRK 6
static int SpN(int t) { return t == 2 ? T.na : t == 3 ? T.nt : T.no; }
static int *SpTrk(int t, int j) { return t == 2 ? &T.a[j].trk : t == 3 ? &T.t[j].trk : &T.o[j].trk; }
static int TrkRows(int t) { int r = 1; for (int j = 0; j < SpN(t); j++) if (*SpTrk(t, j) + 1 > r) r = *SpTrk(t, j) + 1; return r; }
// aynı izde üst üste binen parçaları bir üst ize kaydır, boş izleri kapat
static void NormTracks(void) {
    for (int t = 2; t <= 4; t++) {
        int n = SpN(t);
        for (int j = 0; j < n; j++) {
            int *tr = SpTrk(t, j); if (*tr < 0) *tr = 0; if (*tr >= MAXTRK) *tr = MAXTRK - 1;
            double a = SpStart(t, j), b = a + SpDur(t, j);
            for (int tries = 0; tries < MAXTRK; tries++) {
                BOOL hit = FALSE;
                for (int k = 0; k < j && !hit; k++) if (*SpTrk(t, k) == *tr) { double c = SpStart(t, k), d = c + SpDur(t, k); if (a < d - 0.001 && c < b - 0.001) hit = TRUE; }
                if (!hit) break;
                if (*tr < MAXTRK - 1) (*tr)++; else break;
            }
        }
        int used[MAXTRK] = { 0 }, map[MAXTRK], m = 0;
        for (int j = 0; j < n; j++) used[*SpTrk(t, j)] = 1;
        for (int r = 0; r < MAXTRK; r++) map[r] = used[r] ? m++ : 0;
        for (int j = 0; j < n; j++) *SpTrk(t, j) = map[*SpTrk(t, j)];
    }
}
static double TimelineEnd(void) {
    double e = TotalDur();
    for (int i = 0; i < T.na; i++) if (SpStart(2, i) + SpDur(2, i) > e) e = SpStart(2, i) + SpDur(2, i);
    for (int i = 0; i < T.nt; i++) if (SpStart(3, i) + SpDur(3, i) > e) e = SpStart(3, i) + SpDur(3, i);
    for (int i = 0; i < T.no; i++) if (SpStart(4, i) + SpDur(4, i) > e) e = SpStart(4, i) + SpDur(4, i);
    return e;
}
static int ClipAt(double t, double *local) {
    int k = -1;
    for (int i = 0; i < T.nv; i++) if (VStart(i) <= t + 1e-6) k = i;
    if (k < 0 && T.nv) k = 0;
    if (k >= 0 && local) *local = t - VStart(k);
    return k;
}
static double SrcTime(int i, double local) {
    const VClip *c = &T.v[i];
    if (M[c->m].isImage) return c->in + local;
    if (c->rev) return c->out - local * c->speed;
    return c->in + local * c->speed;
}
static void Fmt(double v, char *out) { snprintf(out, 32, "%.3f", v < 0 ? 0 : v); }
static void FmtTC(double t, wchar_t *out) {
    if (t < 0) t = 0;
    int ms = (int)((t - floor(t)) * 10);
    int s = (int)t, h = s / 3600, m = (s / 60) % 60; s %= 60;
    if (h) wsprintfW(out, L"%d:%02d:%02d.%d", h, m, s, ms); else wsprintfW(out, L"%02d:%02d.%d", m, s, ms);
}
static BOOL IsImageExt(const wchar_t *n) {
    const wchar_t *e = wcsrchr(n, L'.'); if (!e) return FALSE;
    return !lstrcmpiW(e, L".jpg") || !lstrcmpiW(e, L".jpeg") || !lstrcmpiW(e, L".png") || !lstrcmpiW(e, L".bmp") || !lstrcmpiW(e, L".webp");
}
static void DefaultV(VClip *c, int m) {
    memset(c, 0, sizeof(*c));
    c->m = m; c->in = 0; c->out = M[m].isImage ? 5 : M[m].dur; c->vol = 1; c->speed = 1; c->tdur = 1; c->zoom = 100; c->zoom2 = 100; c->ease = 1;
}
// projenin kare oranı (genişlik / yükseklik)
static double ProjAspect(void) {
    static const double R[6] = { 0, 16.0 / 9, 9.0 / 16, 1, 0.8, 21.0 / 9 };
    if (T.aspect > 0 && T.aspect < 6) return R[T.aspect];
    if (T.nv) {
        Media *m = &M[T.v[0].m]; int w = m->w, h = m->h;
        if (T.v[0].rot == 1 || T.v[0].rot == 3) { int t = w; w = h; h = t; }
        if (w > 0 && h > 0) return (double)w / h;
    }
    return 16.0 / 9;
}
static void ProjWH(int shortSide, int *W, int *H) {
    double a = ProjAspect();
    if (a >= 1) { *H = shortSide; *W = (int)(shortSide * a + 0.5); } else { *W = shortSide; *H = (int)(shortSide / a + 0.5); }
    *W &= ~1; *H &= ~1; if (*W < 16) *W = 16; if (*H < 16) *H = 16;
}

// ---------- dış işlem çıktısını akış olarak okuma ----------
typedef void (*StreamFn)(const BYTE *d, DWORD n, void *ctx);
static BOOL RunStream(wchar_t *cmd, StreamFn fn, void *ctx) {
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd, wr; if (!CreatePipe(&rd, &wr, &sa, 1 << 16)) return FALSE;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    STARTUPINFOW si = { sizeof(si) }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = wr; si.hStdError = nul; si.hStdInput = NULL;
    PROCESS_INFORMATION pi;
    BOOL ok = StartPiped(cmd, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, g_tools, &si, &pi);
    CloseHandle(wr); if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { CloseHandle(rd); return FALSE; }
    static __thread BYTE buf[1 << 16]; DWORD got;
    while (ReadFile(rd, buf, sizeof(buf), &got, NULL) && got) fn(buf, got, ctx);
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, 60000);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    return TRUE;
}
typedef struct { BYTE *buf; size_t len, cap; } Grow;
static void GrowFn(const BYTE *d, DWORD n, void *ctx) {
    Grow *g = (Grow *)ctx;
    if (g->len + n > g->cap) return;
    memcpy(g->buf + g->len, d, n); g->len += n;
}
typedef struct { unsigned char *pk; int n, cap; int acc, cnt; } PeakCtx;
static void PeakFn(const BYTE *d, DWORD n, void *ctx) {
    PeakCtx *p = (PeakCtx *)ctx;
    const short *s = (const short *)d; DWORD ns = n / 2;
    for (DWORD i = 0; i < ns; i++) {
        int v = s[i] < 0 ? -s[i] : s[i];
        if (v > p->acc) p->acc = v;
        if (++p->cnt == 4000 / PEAKS_PER_SEC) {
            if (p->n < p->cap) p->pk[p->n++] = (unsigned char)(sqrt(p->acc / 32768.0) * 255);
            p->acc = 0; p->cnt = 0;
        }
    }
}
// film şeridi + ses dalga biçimi üretimi (en fazla 2 dosya aynı anda)
static DWORD WINAPI MediaWorker(LPVOID arg) {
    int i = (int)(INT_PTR)arg;
    WaitForSingleObject(E_sem, INFINITE);
    Media *m = &M[i];
    static __thread wchar_t cmd[MAX_PATH * 3];
    if (m->w > 0) {
        double dur = m->isImage ? 1 : m->dur;
        double step = dur / STRIP_MAX; if (step < 0.5) step = 0.5;
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error %s -i \"%s\" -an -sn -vf \"select='isnan(prev_selected_t)+gte(t-prev_selected_t\\,%d.%03d)',"
                       L"scale=%d:%d:force_original_aspect_ratio=increase,crop=%d:%d\" -fps_mode vfr -frames:v %d -f rawvideo -pix_fmt bgr24 -",
                  g_tools, (!m->isImage && m->dur > 120) ? L"-skip_frame nokey" : L"", m->path,
                  (int)step, (int)((step - (int)step) * 1000), STRIP_W, STRIP_H, STRIP_W, STRIP_H, m->isImage ? 1 : STRIP_MAX);
        Grow g; g.cap = (size_t)STRIP_W * STRIP_H * 3 * STRIP_MAX; g.len = 0; g.buf = (BYTE *)malloc(g.cap);
        if (g.buf && RunStream(cmd, GrowFn, &g)) {
            int n = (int)(g.len / (STRIP_W * STRIP_H * 3));
            if (n > 0) {
                BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
                bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = STRIP_W * n; bi.bmiHeader.biHeight = -STRIP_H;
                bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24; bi.bmiHeader.biCompression = BI_RGB;
                void *bits = NULL;
                HBITMAP hb = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
                if (hb && bits) {
                    int stride = ((STRIP_W * n * 3) + 3) & ~3;
                    for (int k = 0; k < n; k++)
                        for (int y = 0; y < STRIP_H; y++)
                            memcpy((BYTE *)bits + y * stride + k * STRIP_W * 3, g.buf + ((size_t)k * STRIP_H + y) * STRIP_W * 3, STRIP_W * 3);
                    m->stripStep = step; m->stripN = n; m->strip = hb;
                }
            }
        }
        free(g.buf);
        if (E_tl) InvalidateRect(E_tl, NULL, FALSE);
    }
    if (m->hasAudio && !m->isImage) {
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -i \"%s\" -vn -sn -ac 1 -ar 4000 -f s16le -", g_tools, m->path);
        PeakCtx p; memset(&p, 0, sizeof(p));
        p.cap = (int)(m->dur * PEAKS_PER_SEC) + PEAKS_PER_SEC * 2; if (p.cap > PEAKS_PER_SEC * 3600 * 4) p.cap = PEAKS_PER_SEC * 3600 * 4;
        p.pk = (unsigned char *)calloc(p.cap, 1);
        if (p.pk && RunStream(cmd, PeakFn, &p) && p.n > 0) { m->npeaks = p.n; m->peaks = p.pk; }
        else free(p.pk);
        if (E_tl) InvalidateRect(E_tl, NULL, FALSE);
    }
    m->analyzing = 0;
    ReleaseSemaphore(E_sem, 1, NULL);
    return 0;
}
static void Analyze(int i) {
    if (i < 0 || M[i].analyzing || M[i].strip || M[i].peaks || !g_ready) return;
    if (!E_sem) E_sem = CreateSemaphoreW(NULL, 2, 2, NULL);
    if (!E_sem) return;
    M[i].analyzing = 1;
    HANDLE worker = CreateThread(NULL, 0, MediaWorker, (LPVOID)(INT_PTR)i, 0, NULL);
    if (worker) CloseHandle(worker); else M[i].analyzing = 0;
}

// ---------- medya ----------
static int FindMedia(const wchar_t *path) { for (int i = 0; i < nM; i++) if (!lstrcmpiW(M[i].path, path)) return i; return -1; }
static int AddMediaRaw(const wchar_t *path, double dur, int w, int h, double fps, int ha, int im) {
    if (nM >= MAXM) return -1;
    Media *m = &M[nM]; memset(m, 0, sizeof(*m));
    lstrcpynW(m->path, path, MAX_PATH);
    const wchar_t *bs = wcsrchr(path, L'\\'); lstrcpynW(m->name, bs ? bs + 1 : path, 128);
    wchar_t *dot = wcsrchr(m->name, L'.'); if (dot) *dot = 0;
    m->dur = dur; m->w = w; m->h = h; m->fps = fps; m->hasAudio = ha; m->isImage = im;
    return nM++;
}
static int Probe(const wchar_t *path) {
    int f = FindMedia(path); if (f >= 0) return f;
    if (nM >= MAXM) return -1;
    static wchar_t cmd[MAX_PATH * 3];
    wsprintfW(cmd, L"\"%s\\ffprobe.exe\" -v error -show_entries format=duration:stream=codec_type,width,height,avg_frame_rate -of compact=p=0 \"%s\"", g_tools, path);
    char *o = RunCapture(cmd, g_tools, 20000);
    int w = 0, h = 0, ha = 0; double fps = 0, dur = 0;
    if (o) {
        char *line = o;
        while (*line) {
            char *nl = strchr(line, '\n'); if (nl) *nl = 0;
            if (strstr(line, "codec_type=video") && !w) {
                char *p;
                if ((p = strstr(line, "width="))) w = atoi(p + 6);
                if ((p = strstr(line, "height="))) h = atoi(p + 7);
                if ((p = strstr(line, "avg_frame_rate="))) { int a = 0, b = 1; sscanf(p + 15, "%d/%d", &a, &b); if (b) fps = (double)a / b; }
            } else if (strstr(line, "codec_type=audio")) ha = 1;
            if (!strncmp(line, "duration=", 9)) dur = atof(line + 9);
            if (!nl) break;
            line = nl + 1;
        }
        free(o);
    }
    int im = IsImageExt(path);
    if (im) { if (!w) return -1; dur = 3600; ha = 0; }
    else if (dur <= 0.05) return -1;
    int i = AddMediaRaw(path, dur, w, h, fps, ha, im);
    Analyze(i);
    return i;
}

// ---------- proje dosyası ----------
static void EscText(const wchar_t *in, wchar_t *out, int cap) {
    int k = 0;
    for (const wchar_t *p = in; *p && k < cap - 3; p++) {
        if (*p == L'\n') { out[k++] = L'\\'; out[k++] = L'n'; } else if (*p == L'\r') {} else if (*p == L'\t') out[k++] = L' '; else out[k++] = *p;
    }
    out[k] = 0;
}
// ---------- efekt tarayıcısı ----------
// Her efekt bir ffmpeg süzgecidir (MLT avfilter); "Yoğunluk" (0-100) bir ya da iki süzgeç ayarına doğrusal eşlenir: değer = a + b * yoğunluk
typedef struct { const wchar_t *name, *cat, *desc; const char *filt, *p1; double a1, b1; int int1; const char *p2; double a2, b2; int int2; const char *fk, *fv, *fk2, *fv2; int def; } FxDef;
static const FxDef FX[] = {
    { 0 },
    { L"Renk tonunu çevir", L"Renk", L"Tüm renkleri renk çemberinde döndürür.", "hue", "h", 0, 3.6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 30 },
    { L"Canlılık", L"Renk", L"Soluk renkleri canlandırır, ten rengini fazla bozmaz.", "vibrance", "intensity", 0, 0.01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { L"Renkleri soldur (siyah-beyaz)", L"Renk", L"Yoğunluk arttıkça görüntü siyah-beyaza döner.", "hue", "s", 1, -0.01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 100 },
    { L"Görüntü gürültüsünü azalt", L"Netlik", L"Karanlık sahnelerdeki karıncalanmayı temizler.", "hqdn3d", "luma_spatial", 0, 0.1, 0, "chroma_spatial", 0, 0.08, 0, 0, 0, 0, 0, 40 },
    { L"Akıllı netleştirme", L"Netlik", L"Ayrıntıları keskinleştirir, kenarlarda hale oluşturmaz (AMD CAS).", "cas", "strength", 0, 0.01, 0, 0, 0, 0, 0, 0, 0, 0, 0, 50 },
    { L"Film greni", L"Stil", L"Sinema filmi gibi hareketli gren ekler.", "noise", "alls", 0, 0.5, 1, 0, 0, 0, 0, "allf", "t", 0, 0, 30 },
    { L"Çizgi film kenarları", L"Stil", L"Kenarları çizgi film gibi koyu çizgilerle belirginleştirir.", "edgedetect", "high", 0.6, -0.005, 0, 0, 0, 0, 0, "mode", "colormix", "low", "0.05", 60 },
    { L"Pikselleştir", L"Stil", L"Görüntüyü büyük karelere böler (yüz/plaka gizleme için de).", "pixelize", "w", 2, 0.4, 1, "h", 2, 0.4, 1, 0, 0, 0, 0, 40 },
    { L"Renk kayması (glitch)", L"Stil", L"Kırmızı ve mavi kanalları kaydırır.", "rgbashift", "rh", 0, 0.3, 1, "bh", 0, -0.3, 1, 0, 0, 0, 0, 30 },
    { L"Mercek (balık gözü)", L"Stil", L"Görüntüyü aksiyon kamerası gibi büker.", "lenscorrection", "k1", 0, -0.006, 0, "k2", 0, -0.002, 0, 0, 0, 0, 0, 50 },
};
#define NFX ((int)(sizeof FX / sizeof FX[0]))
// ---------- anahtar kareler ----------
static int KfCount(const KF *kf, int n, int key) { int c = 0; for (int i = 0; i < n; i++) if (kf[i].key == key) c++; return c; }
static double KfEval(const KF *kf, int n, int key, double t, double base) {
    const KF *a = NULL, *b = NULL;   // dizi zamana göre sıralı
    for (int i = 0; i < n; i++) if (kf[i].key == key) { if (kf[i].t <= t) a = &kf[i]; else { b = &kf[i]; break; } }
    if (!a && !b) return base; if (!a) return b->v; if (!b) return a->v;
    double f = (t - a->t) / (b->t - a->t > 1e-6 ? b->t - a->t : 1e-6);
    return a->v + (b->v - a->v) * f;
}
static int KfFind(const KF *kf, int n, int key, double t) { for (int i = 0; i < n; i++) if (kf[i].key == key && fabs(kf[i].t - t) < 0.021) return i; return -1; }
static void KfSet(KF *kf, int *n, int key, double t, double v) {
    int i = KfFind(kf, *n, key, t);
    if (i >= 0) { kf[i].v = (float)v; return; }
    if (*n >= MAXKF) return;
    int at = *n; while (at > 0 && kf[at - 1].t > t) at--;
    memmove(&kf[at + 1], &kf[at], sizeof(KF) * (*n - at)); kf[at].key = key; kf[at].t = (float)t; kf[at].v = (float)v; (*n)++;
}
static void KfDel(KF *kf, int *n, int i) { if (i < 0 || i >= *n) return; memmove(&kf[i], &kf[i + 1], sizeof(KF) * (*n - i - 1)); (*n)--; }
// bir klibi loc saniyesinden bölünce: ilk parça önceki kareleri, ikinci parça sonrakileri (kaydırılmış) alır; kesim noktasına ara değer konur
static void KfSplit(KF *a, int *na, KF *b, int *nb, double loc) {
    KF src[MAXKF]; int n = *na; memcpy(src, a, sizeof(KF) * n);
    int keys[MAXKF], nk = 0; for (int i = 0; i < n; i++) { int f = 0; for (int k = 0; k < nk; k++) if (keys[k] == src[i].key) f = 1; if (!f) keys[nk++] = src[i].key; }
    *na = 0; *nb = 0;
    for (int k = 0; k < nk; k++) { double mid = KfEval(src, n, keys[k], loc, 0); KfSet(a, na, keys[k], loc, mid); KfSet(b, nb, keys[k], 0, mid); }
    for (int i = 0; i < n; i++) { if (src[i].t < loc) KfSet(a, na, src[i].key, src[i].t, src[i].v); else if (src[i].t > loc) KfSet(b, nb, src[i].key, src[i].t - loc, src[i].v); }
}
static BOOL KfKey(int ty, int key) {
    if (ty == 1) return key == K_BRI || key == K_CON || key == K_SAT || key == K_TEMP || key == K_SHARP || key == K_BLUR || key == K_VIGN || key == K_VOL || (key >= K_FX0 && key <= K_FX3);
    if (ty == 4) return key == K_OX || key == K_OY || key == K_OSCALE || key == K_OOP || key == K_OVOL;
    return FALSE;
}
static BOOL WriteProjectLine(HANDLE f, const char *line, int n) {
    DWORD written;
    return n > 0 && n < 8192 && WriteFile(f, line, (DWORD)n, &written, NULL) && written == (DWORD)n;
}

static BOOL SerializeProject(HANDLE f) {
    char line[8192];
    int n;
    // kullanılan medyaları yeniden numarala
    int map[MAXM]; int used = 0;
    for (int i = 0; i < nM; i++) map[i] = -1;
#define USE(mi) if (map[mi] < 0) map[mi] = used++
    for (int i = 0; i < T.nv; i++) USE(T.v[i].m);
    for (int i = 0; i < T.na; i++) USE(T.a[i].m);
    for (int i = 0; i < T.no; i++) USE(T.o[i].m);
    n = snprintf(line, 8192, "VDPROJE\t4\nP\t%d\t%d\t%d\n", T.aspect, T.loud, T.duck); if (!WriteProjectLine(f, line, n)) return FALSE;
    for (int u = 0; u < used; u++) for (int i = 0; i < nM; i++) if (map[i] == u) {
        char *p = ToUtf8(M[i].path); if (!p) return FALSE;
        n = snprintf(line, 8192, "M\t%s\t%.3f\t%d\t%d\t%.3f\t%d\t%d\n", p, M[i].dur, M[i].w, M[i].h, M[i].fps, M[i].hasAudio, M[i].isImage);
        free(p); if (!WriteProjectLine(f, line, n)) return FALSE;
    }
    for (int i = 0; i < T.nv; i++) { VClip *c = &T.v[i];
        n = snprintf(line, 8192, "V\t%d\t%.3f\t%.3f\t%.3f\t%d\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n",
                     map[c->m], c->in, c->out, c->vol, c->mute, c->speed, c->rot, c->flip, c->bri, c->con, c->sat, c->fin, c->fout, c->trans, c->tdur,
                     c->fit, c->filter, c->sharp, c->blur, c->vign, c->temp, c->zoom, c->panx, c->pany, c->kb, c->rev, c->denoise, c->zoom2, c->panx2, c->pany2, c->ease);
        if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.na; i++) { AClip *c = &T.a[i];
        n = snprintf(line, 8192, "A\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%d\t%d\n", map[c->m], c->in, c->out, c->start, c->vol, c->fin, c->fout);
        if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.no; i++) { OClip *c = &T.o[i];
        n = snprintf(line, 8192, "O\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", map[c->m], c->in, c->out, c->start, c->vol, c->x, c->y, c->scale, c->op, c->fin, c->fout, c->key, c->ksim);
        if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.nt; i++) { TClip *c = &T.t[i];
        wchar_t esc[600]; EscText(c->text, esc, 600);
        char *u = ToUtf8(esc); if (!u) return FALSE;
        n = snprintf(line, 8192, "T\t%.3f\t%.3f\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n", c->start, c->dur, c->size, c->color, c->pos, c->box, c->font, c->anim, u);
        free(u); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.nmk; i++) { n = snprintf(line, 8192, "K\t%.3f\n", T.mk[i]); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.nv; i++) for (int q = 0; q < 4; q++) if (T.v[i].fx[q]) { n = snprintf(line, 8192, "X\t%d\t%d\t%d\t%d\n", i, q, T.v[i].fx[q], T.v[i].fxa[q]); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.nv; i++) for (int k = 0; k < T.v[i].nkf; k++) { n = snprintf(line, 8192, "F\t1\t%d\t%d\t%.3f\t%.3f\n", i, T.v[i].kf[k].key, T.v[i].kf[k].t, T.v[i].kf[k].v); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int i = 0; i < T.no; i++) for (int k = 0; k < T.o[i].nkf; k++) { n = snprintf(line, 8192, "F\t4\t%d\t%d\t%.3f\t%.3f\n", i, T.o[i].kf[k].key, T.o[i].kf[k].t, T.o[i].kf[k].v); if (!WriteProjectLine(f, line, n)) return FALSE; }
    for (int t = 2; t <= 4; t++) for (int j = 0; j < SpN(t); j++) if (*SpTrk(t, j)) { n = snprintf(line, 8192, "R\t%d\t%d\t%d\n", t, j, *SpTrk(t, j)); if (!WriteProjectLine(f, line, n)) return FALSE; }   // iz numaraları (eski sürümler bu satırı yok sayar)
    return TRUE;
}

// Aynı klasörde tamamlanan dosyayı tek işlemde eski projenin yerine geçir.
static BOOL WriteProject(const wchar_t *path) {
    wchar_t dir[MAX_PATH], tmp[MAX_PATH], *name = NULL;
    if (!path || !*path) return FALSE;
    DWORD len = GetFullPathNameW(path, MAX_PATH, dir, &name);
    if (!len || len >= MAX_PATH || !name) return FALSE;
    *name = 0;
    if (!GetTempFileNameW(dir, L"vdp", 0, tmp)) return FALSE;
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    BOOL ok = FALSE;
    if (f != INVALID_HANDLE_VALUE) {
        ok = SerializeProject(f) && FlushFileBuffers(f);
        if (!CloseHandle(f)) ok = FALSE;
    }
    if (ok) ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) DeleteFileW(tmp);
    return ok;
}
// Check framing and capacity before changing the live timeline.
static BOOL ProjectFrame(const char *buf, size_t size) {
    if (size < 10 || memchr(buf, 0, size) || memcmp(buf, "VDPROJE\t", 8) ||
        buf[8] < '1' || buf[8] > '4') return FALSE;
    const char *line = buf + 9;
    if (*line == '\r') line++;
    if (*line != '\n' || buf[size-1] != '\n') return FALSE;
    int limits[256] = {0};
    limits['P'] = 1; limits['M'] = MAXM; limits['T'] = MAXT; limits['V'] = MAXV;
    limits['A'] = MAXA; limits['O'] = MAXO; limits['K'] = MAXMK;
    BOOL settings = FALSE;
    for (line++; *line; ) {
        const char *end = strchr(line, '\n');
        if (!end || end-line < 3 || line[1] != '\t') return FALSE;
        unsigned char type = (unsigned char)*line;
        if (strchr("PMTVAOK", type)) {
            if (--limits[type] < 0) return FALSE;
        } else if (!strchr("XFR", type)) return FALSE;
        if (type == 'P') settings = TRUE;
        line = end + 1;
    }
    return buf[8] != '4' || settings;
}

static BOOL ReadProject(const wchar_t *path) {
    char *buf = ReadTextFile(path, 8 * 1024 * 1024);
    if (!buf || !ProjectFrame(buf, strlen(buf))) { free(buf); return FALSE; }
    TL *previous = malloc(sizeof(TL));
    if (!previous) { free(buf); return FALSE; }
    int savedMedia = nM;
    *previous = T;
    memset(&T, 0, sizeof(T));
    int map[MAXM]; int nmap = 0, ver = 1;
    // Dosyası silinmiş ya da taşınmış medyanın klipleri atlanır, projenin geri kalanı açılır. Dosyadaki klip sırası ->
    // yüklenen klip (-1: atlandı): efekt, anahtar kare ve iz satırları doğru klibe uygulansın.
    int vmap[MAXV], amap[MAXA], omap[MAXO]; int nvf = 0, naf = 0, nof = 0;
    char *line = buf;
    while (*line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        if (!strncmp(line, "VDPROJE\t", 8)) ver = atoi(line + 8);
        else if (line[0] == 'P' && line[1] == '\t') { if (sscanf(line + 2, "%d\t%d\t%d", &T.aspect, &T.loud, &T.duck) < (ver >= 4 ? 3 : 1)) goto invalid; if (T.aspect < 0 || T.aspect > 5) T.aspect = 0; }
        else if (line[0] == 'M' && line[1] == '\t' && nmap < MAXM) {
            char *t = strchr(line + 2, '\t'); double dur = 0, fps = 0; int w = 0, h = 0, ha = 0, im = 0;
            if (t) {
                *t = 0;
                int fields = sscanf(t + 1, "%lf\t%d\t%d\t%lf\t%d\t%d", &dur, &w, &h, &fps, &ha, &im);
                if ((ver == 4 && fields != 6) || !isfinite(dur) || dur < 0 || !isfinite(fps) ||
                    fps < 0 || w < 0 || h < 0) goto invalid;
            } else if (ver == 4) goto invalid;
            wchar_t *wp = FromUtf8(line + 2);
            if (!wp) goto invalid;
            int idx = -1;
            if (wcslen(wp) < MAX_PATH && FileExists(wp)) { idx = FindMedia(wp); if (idx < 0) { idx = AddMediaRaw(wp, dur, w, h, fps, ha, im || IsImageExt(wp)); } }
            free(wp);
            map[nmap++] = idx;   // -1: dosya yok, bu medyanın klipleri atlanır
        } else if (line[0] == 'V' && line[1] == '\t' && nvf < MAXV) {
            VClip c; memset(&c, 0, sizeof(c)); c.speed = 1; c.tdur = 1; c.zoom = 100; c.zoom2 = 100; c.ease = 1;
            int got = sscanf(line + 2, "%d\t%lf\t%lf\t%lf\t%d\t%lf\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%lf\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d",
                             &c.m, &c.in, &c.out, &c.vol, &c.mute, &c.speed, &c.rot, &c.flip, &c.bri, &c.con, &c.sat, &c.fin, &c.fout, &c.trans, &c.tdur,
                             &c.fit, &c.filter, &c.sharp, &c.blur, &c.vign, &c.temp, &c.zoom, &c.panx, &c.pany, &c.kb, &c.rev, &c.denoise, &c.zoom2, &c.panx2, &c.pany2, &c.ease);
            if (ver < 2) { c.speed = 1; c.rot = c.flip = c.bri = c.con = c.sat = c.fin = c.fout = c.trans = 0; c.tdur = 1; }
            if (ver < 3 || got < 27) { c.fit = c.filter = c.sharp = c.blur = c.vign = c.temp = c.panx = c.pany = c.kb = c.rev = c.denoise = 0; c.zoom = 100; }
            if (got < 31) { c.zoom2 = 100; c.panx2 = c.pany2 = 0; c.ease = 1; if (c.kb == 3) c.kb = 0; }
            if (c.speed <= 0) c.speed = 1; if (c.zoom < 100) c.zoom = 100; if (c.zoom2 < 100) c.zoom2 = 100; if (c.kb < 0 || c.kb > 3) c.kb = 0;
            if (c.trans < 0 || c.trans >= NTRANS) c.trans = 0; if (c.filter < 0 || c.filter >= NFILT) c.filter = 0; if (c.fit < 0 || c.fit > 2) c.fit = 0;
            if (got >= (ver == 4 ? 31 : 5) && isfinite(c.in) && isfinite(c.out) && c.in >= 0 && isfinite(c.tdur) && isfinite(c.speed) && isfinite(c.vol) && c.out > c.in && c.m >= 0 && c.m < nmap) {
                if (map[c.m] >= 0) { c.m = map[c.m]; vmap[nvf++] = T.nv; T.v[T.nv++] = c; } else vmap[nvf++] = -1;
            } else goto invalid;
        } else if (line[0] == 'A' && line[1] == '\t' && naf < MAXA) {
            AClip c; memset(&c, 0, sizeof(c));
            if (sscanf(line + 2, "%d\t%lf\t%lf\t%lf\t%lf\t%d\t%d", &c.m, &c.in, &c.out, &c.start, &c.vol, &c.fin, &c.fout) == 7 && isfinite(c.in) && isfinite(c.out) && c.in >= 0 && c.out > c.in
                && isfinite(c.start) && isfinite(c.vol) && c.m >= 0 && c.m < nmap) {
                if (map[c.m] >= 0) { c.m = map[c.m]; amap[naf++] = T.na; T.a[T.na++] = c; } else amap[naf++] = -1;
            } else goto invalid;
        } else if (line[0] == 'O' && line[1] == '\t' && nof < MAXO) {
            OClip c; memset(&c, 0, sizeof(c)); c.ksim = 25;
            if (sscanf(line + 2, "%d\t%lf\t%lf\t%lf\t%lf\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d", &c.m, &c.in, &c.out, &c.start, &c.vol, &c.x, &c.y, &c.scale, &c.op, &c.fin, &c.fout, &c.key, &c.ksim) >= (ver == 4 ? 13 : 11)
                && isfinite(c.in) && isfinite(c.out) && c.in >= 0 && c.out > c.in && isfinite(c.start) && isfinite(c.vol)
                && (c.key >= 0 && c.key <= 2) && (c.ksim >= 1 && c.ksim <= 80)
                && c.m >= 0 && c.m < nmap) {
                if (map[c.m] >= 0) { c.m = map[c.m]; omap[nof++] = T.no; T.o[T.no++] = c; } else omap[nof++] = -1;
            } else goto invalid;
        } else if (line[0] == 'K' && line[1] == '\t' && T.nmk < MAXMK) {
            double mark;
            if (sscanf(line + 2, "%lf", &mark) != 1 || !isfinite(mark) || mark < 0) goto invalid;
            T.mk[T.nmk++] = mark;
        }
        else if (line[0] == 'X' && line[1] == '\t') {   // efekt
            int j = -1, q = -1, fx = 0, a = 0;
            if (sscanf(line + 2, "%d\t%d\t%d\t%d", &j, &q, &fx, &a) == 4 && j >= 0 && j < nvf && q >= 0 && q < 4 && fx > 0 && fx < NFX) {
                if ((j = vmap[j]) >= 0) { T.v[j].fx[q] = fx; T.v[j].fxa[q] = a < 0 ? 0 : a > 100 ? 100 : a; }
            } else goto invalid;
        }
        else if (line[0] == 'F' && line[1] == '\t') {   // anahtar kare
            int ty = 0, j = -1, key = 0; double t = 0, v = 0;
            if (sscanf(line + 2, "%d\t%d\t%d\t%lf\t%lf", &ty, &j, &key, &t, &v) == 5 && KfKey(ty, key) && isfinite(t) && isfinite(v) && t >= 0) {
                if (ty == 1 && j >= 0 && j < nvf) { if ((j = vmap[j]) >= 0) KfSet(T.v[j].kf, &T.v[j].nkf, key, t, v); }
                else if (ty == 4 && j >= 0 && j < nof) { if ((j = omap[j]) >= 0) KfSet(T.o[j].kf, &T.o[j].nkf, key, t, v); }
                else goto invalid;
            } else goto invalid;
        }
        else if (line[0] == 'R' && line[1] == '\t') {   // iz numarası: 2 müzik, 3 yazı, 4 katman (dosyadaki sıraya göre)
            int t = 0, j = -1, r = 0;
            if (sscanf(line + 2, "%d\t%d\t%d", &t, &j, &r) != 3 || t < 2 || t > 4 || j < 0 || r < 0 || r >= MAXTRK) goto invalid;
            if (t == 2) { if (j >= naf) goto invalid; j = amap[j]; }
            else if (t == 4) { if (j >= nof) goto invalid; j = omap[j]; }
            else if (j >= T.nt) goto invalid;
            if (j >= 0) *SpTrk(t, j) = r;
        }
        else if (line[0] == 'T' && line[1] == '\t' && T.nt < MAXT) {
            TClip c; memset(&c, 0, sizeof(c));
            int nf = ver >= 3 ? 8 : 6;
            char *p = line + 2; int fld = 0; char *txt = NULL;
            for (char *q = p; *q; q++) if (*q == '\t') { fld++; if (fld == nf) { txt = q + 1; break; } }
            int ok = txt && (ver >= 3 ? sscanf(p, "%lf\t%lf\t%d\t%d\t%d\t%d\t%d\t%d", &c.start, &c.dur, &c.size, &c.color, &c.pos, &c.box, &c.font, &c.anim) == 8
                                      : sscanf(p, "%lf\t%lf\t%d\t%d\t%d\t%d", &c.start, &c.dur, &c.size, &c.color, &c.pos, &c.box) == 6);
            if (!ok || !isfinite(c.start) || !isfinite(c.dur)) goto invalid;
            if (ok) {
                wchar_t *w = FromUtf8(txt); if (!w) goto invalid; int k = 0;
                for (wchar_t *s = w; *s && k < 250; s++) { if (s[0] == L'\\' && s[1] == L'n') { c.text[k++] = L'\r'; c.text[k++] = L'\n'; s++; } else c.text[k++] = *s; }
                c.text[k] = 0; free(w);
                if (ver < 3) c.pos = c.pos == 0 ? 1 : c.pos == 1 ? 4 : 7;
                if (c.color < 0 || c.color > 5) c.color = 0; if (c.pos < 0 || c.pos > 8) c.pos = 7; if (c.size < 2) c.size = 7;
                if (c.font < 0 || c.font >= NFONT) c.font = 0; if (c.anim < 0 || c.anim > 2) c.anim = 0;
                T.t[T.nt++] = c;
            }
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(previous); free(buf);
    for (int i = savedMedia; i < nM; i++) Analyze(i);
    NormTracks();
    return TRUE;
invalid:
    nM = savedMedia;
    T = *previous;
    free(previous); free(buf);
    return FALSE;
}
static void AutoSave(void) {
    if (!WriteProject(E_proj)) SetStatusText(TR(L"Proje dosyası yazılamadı."));
}

// ---------- geri al / yinele ----------
static int TLTotalH(void);
static void Relayout(void);
static int E_lastTLH = 0;
static void Changed(void) {
    NormTracks();
    if (E_tl && TLTotalH() != E_lastTLH) Relayout();
    E_previewDirty = TRUE; AutoSave();
    if (E_eng && E_video) SetTimer(E_video, 1, 300, NULL);
    InvalidateRect(E_tl, NULL, FALSE);
    if (E_props) InvalidateRect(E_props, NULL, FALSE);
}
static void PushUndo(void) {
    if (!U) { U = (TL *)malloc(sizeof(TL) * MAXUNDO); Rd = (TL *)malloc(sizeof(TL) * MAXUNDO); if (!U || !Rd) { free(U); free(Rd); U = Rd = NULL; return; } }
    if (nU == MAXUNDO) { memmove(U, U + 1, sizeof(TL) * (MAXUNDO - 1)); nU--; }
    U[nU++] = T; nRd = 0;
}
static void Undo(void) { if (!nU) return; if (nRd < MAXUNDO) Rd[nRd++] = T; T = U[--nU]; selType = 0; selIdx = -1; Changed(); UpdateProps(); Relayout(); SeekTo(playhead); }
static void Redo(void) { if (!nRd) return; if (nU < MAXUNDO) U[nU++] = T; T = Rd[--nRd]; selType = 0; selIdx = -1; Changed(); UpdateProps(); Relayout(); SeekTo(playhead); }

// yeşil/mavi ekran: rengi saydam yap, kenarlardaki renk taşmasını (yeşil hale) temizle
static void KeyChain(const OClip *o, char *g, int cap) {
    g[0] = 0;
    if (o->key == 1 || o->key == 2)
        snprintf(g, cap, ",chromakey=color=%s:similarity=%.3f:blend=0.08,format=gbrap,despill=type=%s", o->key == 1 ? "0x00FF00" : "0x0000FF", o->ksim / 100.0, o->key == 1 ? "green" : "blue");
}
// ---------- klip görüntü zinciri (önizleme ve dışa aktarma aynı zinciri kullanır) ----------
// tOff/tDur: Ken Burns için zamanın başlangıcı ve süresi (önizlemede kaynak zamanı, dışa aktarmada efektif zaman)
static int BuildVChain(int i, int W, int H, double tOff, double tDur, char *o, int cap, const char *tag) {
    VClip *c = &T.v[i];
    int n = 0; o[0] = 0;
#define CA(...) do { n += snprintf(o + n, cap - n, __VA_ARGS__); if (n >= cap) n = cap - 1; } while (0)
#define SEP() do { if (n) CA(","); } while (0)
    CA("format=yuv420p");   // donanım kod çözücüden gelen nv12 kareleri bazı filtreleri bozar
    if (c->rot == 1) { SEP(); CA("transpose=1"); } else if (c->rot == 2) { SEP(); CA("hflip,vflip"); } else if (c->rot == 3) { SEP(); CA("transpose=2"); }
    if (c->flip) { SEP(); CA("hflip"); }
    if (c->zoom > 100 && c->kb != 3) {
        double z = c->zoom / 100.0, px = 0.5 + c->panx / 200.0, py = 0.5 + c->pany / 200.0;
        SEP(); CA("crop=trunc(iw/%.4f/2)*2:trunc(ih/%.4f/2)*2:(iw-ow)*%.4f:(ih-oh)*%.4f", z, z, px, py);
    }
    if (c->fit == 1) {
        int bw = W / 8 < 16 ? 16 : (W / 8) & ~1, bh = H / 8 < 16 ? 16 : (H / 8) & ~1;
        SEP(); CA("split[ba%s][bb%s];[ba%s]scale=%d:%d:force_original_aspect_ratio=increase,crop=%d:%d,boxblur=6:2,scale=%d:%d[bg%s];"
                  "[bb%s]scale=%d:%d:force_original_aspect_ratio=decrease[fg%s];[bg%s][fg%s]overlay=(W-w)/2:(H-h)/2",
                  tag, tag, tag, bw, bh, bw, bh, W, H, tag, tag, W, H, tag, tag, tag);
    } else if (c->fit == 2) { SEP(); CA("scale=%d:%d:force_original_aspect_ratio=increase,crop=%d:%d", W, H, W, H); }
    else { SEP(); CA("scale=%d:%d:force_original_aspect_ratio=decrease,pad=%d:%d:(ow-iw)/2:(oh-ih)/2:black", W, H, W, H); }
    // Not: scale eval=frame kare boyutunu değiştirince sonraki crop iw/ih'yi ilk boyutla bilir; bu yüzden
    // kesme konumu iw yerine W*Z üzerinden hesaplanır (yoksa görüntü sol üst köşeye kayar).
    if (((c->kb == 1 || c->kb == 2) || (c->kb == 3 && (c->zoom > 100 || c->zoom2 > 100))) && tDur > 0.1) {
        char P[96], E[400], Z[520];
        double z1, z2, x1 = 0.5, x2 = 0.5, y1 = 0.5, y2 = 0.5;
        snprintf(P, sizeof P, "min(1\\,max(0\\,(t-%.3f)/%.3f))", tOff, tDur);
        if (c->kb == 3) {
            z1 = c->zoom / 100.0; z2 = c->zoom2 / 100.0;
            x1 = 0.5 + c->panx / 200.0; x2 = 0.5 + c->panx2 / 200.0; y1 = 0.5 + c->pany / 200.0; y2 = 0.5 + c->pany2 / 200.0;
        } else { z1 = c->kb == 1 ? 1.0 : 1.18; z2 = c->kb == 1 ? 1.18 : 1.0; }
        if (c->kb != 3 || c->ease) snprintf(E, sizeof E, "(%s*%s*(3-2*%s))", P, P, P); else snprintf(E, sizeof E, "%s", P);
        snprintf(Z, sizeof Z, "(%.4f+(%.4f)*%s)", z1, z2 - z1, E);
        SEP(); CA("scale=w='trunc(%d*%s/2)*2':h=-2:eval=frame,crop=%d:%d:x='max(0\\,floor((%d*%s-%d)*(%.4f+(%.4f)*%s)-1))':y='max(0\\,floor((%d*%s-%d)*(%.4f+(%.4f)*%s)-1))'",
                  W, Z, W, H, W, Z, W, x1, x2 - x1, E, H, Z, H, y1, y2 - y1, E);
    }
    SEP(); CA("setsar=1");
    if (c->bri || c->con || c->sat) { SEP(); CA("eq=brightness=%.3f:contrast=%.3f:saturation=%.3f", c->bri / 200.0, 1 + c->con / 100.0, 1 + c->sat / 100.0); }
    if (c->temp) { SEP(); CA("colortemperature=temperature=%d", 6500 - c->temp * 35); }
    if (c->filter > 0 && c->filter < NFILT) { SEP(); CA("%s", FILTFF[c->filter]); }
    if (c->sharp > 0) { SEP(); CA("unsharp=5:5:%.2f", c->sharp / 50.0); }
    if (c->blur > 0) { SEP(); CA("gblur=sigma=%.2f", c->blur / 8.0); }
    if (c->vign > 0) { SEP(); CA("vignette=angle=%.3f", 0.2 + c->vign / 100.0 * 0.9); }
    return n;
}
static const char *DenoiseAF(void) { return "highpass=f=80,afftdn=nf=-25"; }

// ---------- önizleme ----------
static void EdWake(void *d) { (void)d; PostMessageW(g_hwnd, WM_ED_MPV, 0, 0); }
static int E_engTried = 0;
static void EngDecide(void) {
    if (E_engTried) return; E_engTried = 1;
    if (!GetSettingInt(L"EditorMotor", 1) || !EngAvailable()) return;
    if (EngInit()) { E_eng = 1; wchar_t t[MAX_PATH]; GetTempPathW(MAX_PATH, t); PathJoin(E_engFile, t, L"VideoDownloader_onizleme.mlt"); }
    else { wchar_t m[400]; wsprintfW(m, TR(L"Profesyonel motor açılamadı, basit önizleme kullanılıyor. (%s)"), EngError()); SetStatusText(m); }
#ifdef VD_TEST
    { char b[400]; char *u = ToUtf8(EngError()); snprintf(b, sizeof b, "ENG decide eng=%d err=%s", E_eng, u); free(u); TestLog(b); }
#endif
}
static void EnsureMpv(void) {
    EngDecide();
    if (E_eng) return;
    if (E_mpv || !g_ready) return;
    E_mpv = MpvCreateEmbedded(E_video, FALSE);
    if (!E_mpv) return;
    MpvSetH(E_mpv, "pause", "yes");
    MpvSetH(E_mpv, "hwdec", "auto-copy-safe");   // efekt zinciri (libavfilter) için kareler sistem belleğinde olmalı
    MpvObserveH(E_mpv, 1, "time-pos", MPV_FORMAT_DOUBLE);
    MpvObserveH(E_mpv, 2, "playlist-pos", MPV_FORMAT_INT64);
    MpvObserveH(E_mpv, 4, "eof-reached", MPV_FORMAT_FLAG);
    MpvHookAddH(E_mpv, 77, "on_load");
#ifdef VD_TEST
    { wchar_t *up = NULL; if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Downloads, 0, NULL, &up))) { wchar_t lp[MAX_PATH]; wsprintfW(lp, L"%s\\vd_mpv_log.txt", up); char *u = ToUtf8(lp); MpvSetH(E_mpv, "log-file", u); free(u); CoTaskMemFree(up); } }
#endif
    MpvWakeupH(E_mpv, EdWake, NULL);
    E_mus = MpvCreateEmbedded(NULL, TRUE);
    if (E_mus) MpvSetH(E_mus, "pause", "yes");
}
static void EnsureOvl(void) {
    if (E_ovm || !g_ready || !E_ovw) return;
    E_ovm = MpvCreateEmbedded(E_ovw, FALSE);
    if (E_ovm) { MpvSetH(E_ovm, "pause", "yes"); MpvSetH(E_ovm, "keepaspect", "no"); MpvSetH(E_ovm, "hwdec", "auto-copy-safe"); }   // yeşil ekran filtresi için kareler sistem belleğinde
}
static void ClipOpts(int i, char *opt, size_t cap) {
    VClip *c = &T.v[i];
    char a[32], b[32]; Fmt(c->in, a); Fmt(c->out, b);
    if (M[c->m].isImage) snprintf(opt, cap, "image-display-duration=%.3f", c->out - c->in);
    else snprintf(opt, cap, "start=%s,end=%s,speed=%.3f,volume=%d", a, b, c->speed, c->mute ? 0 : (int)(c->vol * 100 + 0.5));
}
// mpv bir klibi açmadan hemen önce (on_load) o klibin efekt zincirini uygular
static void ApplyClipFilters(int i) {
    if (i < 0 || i >= T.nv) return;
    VClip *c = &T.v[i];
    char *ch = (char *)malloc(4096), *vf = (char *)malloc(4300);
    if (!ch || !vf) { free(ch); free(vf); return; }
    BuildVChain(i, E_PW, E_PH, c->in, c->out - c->in, ch, 4096, "p");
    snprintf(vf, 4300, "lavfi=graph=%%%d%%%s", (int)strlen(ch), ch);   // mpv'nin uzunluklu tırnaklama biçimi
    MpvSetH(E_mpv, "file-local-options/vf", vf);
    if (c->denoise && !M[c->m].isImage) {
        snprintf(vf, 4300, "scaletempo2=min-speed=0.01:max-speed=100,lavfi=graph=%%%d%%%s", (int)strlen(DenoiseAF()), DenoiseAF());
        MpvSetH(E_mpv, "file-local-options/af", vf);
    }
    free(ch); free(vf);
}
static void RebuildPreview(void) {
    EnsureMpv();
    if (E_eng) {
        KillTimer(E_video, 1);
        E_previewDirty = FALSE;
        if (!T.nv && !T.no && !T.nt) { EngClose(); InvalidateRect(E_video, NULL, TRUE); return; }
        BOOL ok = WriteMltFull(E_engFile) && EngLoad(E_engFile, E_video, E_PW, E_PH, (int)floor(playhead * ProjFps() + 0.5));
        if (ok && E_playing) EngPlay(TRUE);
#ifdef VD_TEST
        { char b[400]; char *u = ToUtf8(EngError()); snprintf(b, sizeof b, "ENG load ok=%d len=%d err=%s", ok, EngLength(), u); free(u); TestLog(b); }
#endif
        if (!ok) { wchar_t m[400]; wsprintfW(m, TR(L"Önizleme hazırlanamadı: %s"), EngError()); SetStatusText(m); }
        return;
    }
    if (!E_mpv) return;
    MpvCmdH(E_mpv, "playlist-clear", NULL, NULL, NULL, NULL);
    for (int i = 0; i < T.nv; i++) {
        char *u = ToUtf8(M[T.v[i].m].path), opt[300];
        ClipOpts(i, opt, sizeof(opt));
        MpvCmdH(E_mpv, "loadfile", u, i == 0 ? "replace" : "append", "-1", opt);
        free(u);
    }
    if (!T.nv) MpvCmdH(E_mpv, "stop", NULL, NULL, NULL, NULL);
    E_previewDirty = FALSE;
    E_plpos = -1; E_loadPending = T.nv > 0;
}
// yazıların önizlemesi (mpv OSD, ASS biçimi; animasyonlar burada hesaplanır)
static void UpdateOverlay(void) {
    if (E_eng) return;
    if (!E_mpv) return;
    int resy = 720, resx = (int)(720 * ProjAspect() + 0.5);
    char *data = (char *)malloc(16384); if (!data) return; int k = 0; data[0] = 0;
    for (int i = 0; i < T.nt; i++) {
        TClip *t = &T.t[i];
        if (playhead < t->start || playhead >= t->start + t->dur) continue;
        double a = 1, slide = 0, lt = playhead - t->start, rt = t->start + t->dur - playhead;
        if (t->anim) { double f = lt < 0.4 ? lt / 0.4 : 1, g = rt < 0.4 ? rt / 0.4 : 1; a = f < g ? f : g; }
        if (t->anim == 2 && lt < 0.4) slide = (1 - lt / 0.4) * resy * 0.05;
        if (a < 0) a = 0;
        unsigned c = COLRGB[t->color];
        unsigned bgr = ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF);
        int row = t->pos / 3, col = t->pos % 3;
        int an = (row == 0 ? 7 : row == 1 ? 4 : 1) + col;
        int x = col == 0 ? (int)(resx * 0.05) : col == 1 ? resx / 2 : (int)(resx * 0.95);
        int y = row == 0 ? (int)(resy * 0.07) : row == 1 ? resy / 2 : (int)(resy * 0.90);
        y += (int)slide;
        int fs = (int)((resx < resy ? resx : resy) * t->size / 100.0 * 1.15);
        int alpha = (int)(255 * (1 - a));
        int previous = k;
        if (k) data[k++] = '\n';
        int count = snprintf(data + k, 16384 - k, "{\\an%d\\pos(%d,%d)\\fn%s\\b%d\\fs%d\\c&H%06X&\\3c&H000000&\\shad0\\bord%d\\alpha&H%02X&%s}",
                      an, x, y, FONTASS[t->font], FONTBOLD[t->font], fs, bgr, t->box ? fs / 4 + 4 : (t->color == 5 ? 0 : 3), alpha,
                      t->box ? "\\3a&H70&" : "");
        if (count < 0 || count >= 16384 - k - 8) { k = previous; data[k] = 0; break; }
        k += count;
        char *u = ToUtf8(t->text);
        if (!u) { k = previous; data[k] = 0; break; }
        for (char *p = u; *p && k < 16384 - 8; p++) {
            if (*p == '\r') continue;
            if (*p == '\n') { data[k++] = '\\'; data[k++] = 'N'; }
            else if (*p == '{') data[k++] = '(';
            else if (*p == '}') data[k++] = ')';
            else if (*p == '\\') data[k++] = '/';
            else data[k++] = *p;
        }
        data[k] = 0; free(u);
    }
    if (k || E_overlayOn) {
        char rx[16], ry[16]; snprintf(rx, 16, "%d", resx); snprintf(ry, 16, "%d", resy);
        const char *args[] = { "osd-overlay", "1", k ? "ass-events" : "none", data, rx, ry, NULL };
        MpvCmdArrH(E_mpv, args);
        E_overlayOn = k > 0;
    }
    free(data);
}
// katman (resim içinde resim) önizlemesi: ayrı bir mpv, video penceresinin üstünde
static int OvlAt(double t) { int k = -1; for (int j = 0; j < T.no; j++) if (t >= T.o[j].start && t < T.o[j].start + SpDur(4, j)) k = j; return k; }
// Yeşil ekranlı katmanın gerçek önizlemesi: katman penceresi saydam olamadığından, duraklatılmışken
// ffmpeg ile o anki kareyi (alttaki video + arka planı kaldırılmış katman) resim olarak çizip katman mpv'sinde gösteririz.
static HWND E_keyw = NULL;                       // yalnızca ileti almak için (görünmez)
static volatile LONG K_gen = 0; static HANDLE K_ev = NULL, K_thr = NULL;
static CRITICAL_SECTION K_cs; static wchar_t *K_cmd = NULL; static LONG K_reqGen = 0;
static wchar_t K_file[2][MAX_PATH]; static int K_reqSlot = 0;
static RECT K_reqRect, K_rect; static int K_showing = 0, K_showK = -1, K_reqK = -1;
static char K_vfcur[240] = "";
#define WM_KEY_DONE (WM_APP + 33)
static void NoopFn(const BYTE *d, DWORD n, void *ctx) { (void)d; (void)n; (void)ctx; }
static LRESULT CALLBACK KeyProc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_KEY_DONE) {
        { char t[96]; snprintf(t, sizeof t, "KEY done gen=%ld cur=%ld", (long)w, (long)K_gen); TestLog(t); }
        if ((LONG)w != K_gen || E_playing || !E_ovm) return 0;
        char *u = ToUtf8(K_file[l & 1]);
        MpvSetH(E_ovm, "vf", ""); K_vfcur[0] = 0;
        MpvCmdH(E_ovm, "loadfile", u, "replace", "-1", "image-display-duration=inf");
        free(u);
        EnterCriticalSection(&K_cs); K_rect = K_reqRect; K_showK = K_reqK; LeaveCriticalSection(&K_cs);
        K_showing = 1; E_curOv = -3;
        SetWindowPos(E_ovw, HWND_TOP, K_rect.left, K_rect.top, K_rect.right - K_rect.left, K_rect.bottom - K_rect.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return 0;
    }
    return DefWindowProcW(h, msg, w, l);
}
static DWORD WINAPI KeyWorker(LPVOID a) {
    (void)a;
    for (;;) {
        WaitForSingleObject(K_ev, INFINITE);
        EnterCriticalSection(&K_cs); wchar_t *cmd = K_cmd; K_cmd = NULL; LONG g = K_reqGen; int slot = K_reqSlot; LeaveCriticalSection(&K_cs);
        if (!cmd) continue;
        DeleteFileW(K_file[slot]);
        BOOL ran = g == K_gen && RunStream(cmd, NoopFn, NULL);
        BOOL ok = ran && FileExists(K_file[slot]);
        { char t[96]; snprintf(t, sizeof t, "KEY run gen=%ld cur=%ld ok=%d", (long)g, (long)K_gen, ok); TestLog(t); }
        if (ok && g == K_gen) PostMessageW(E_keyw, WM_KEY_DONE, (WPARAM)g, slot);
        free(cmd);
    }
    return 0;
}
static void KeyHide(void) { InterlockedIncrement(&K_gen); }
// k: görünen katman. Duraklatılmış ve yeşil ekran açıksa birleşik kareyi iste.
static void KeyRequest(int k) {
    if (k < 0 || E_playing || !T.o[k].key || !T.nv) { KeyHide(); return; }
    if (!E_keyw) {
        WNDCLASSW wc = { 0 }; wc.hInstance = GetModuleHandleW(NULL); wc.lpfnWndProc = KeyProc; wc.lpszClassName = L"VDEdKey"; RegisterClassW(&wc);
        E_keyw = CreateWindowW(L"VDEdKey", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
        if (!E_keyw) return;
        wchar_t tmp[MAX_PATH]; DWORD tempLen = GetTempPathW(MAX_PATH, tmp);
        if (!tempLen || tempLen >= MAX_PATH - 32) { DestroyWindow(E_keyw); E_keyw = NULL; return; }
        for (int q = 0; q < 2; q++) wsprintfW(K_file[q], L"%sVideoDownloader_katman%d.bmp", tmp, q);
        InitializeCriticalSection(&K_cs); K_ev = CreateEventW(NULL, FALSE, FALSE, NULL); K_thr = K_ev ? CreateThread(NULL, 0, KeyWorker, NULL, 0, NULL) : NULL;
        if (!K_thr) {
            if (K_ev) CloseHandle(K_ev);
            K_ev = NULL; DeleteCriticalSection(&K_cs);
            DestroyWindow(E_keyw); E_keyw = NULL; return;
        }
    }
    OClip *o = &T.o[k]; Media *om = &M[o->m];
    double tv = playhead; if (tv > TotalDur() - 0.02) tv = TotalDur() - 0.02; if (tv < 0) tv = 0;
    double loc; int i = ClipAt(tv, &loc); if (i < 0) { KeyHide(); return; }
    VClip *c = &T.v[i]; Media *bm = &M[c->m];
    int PW = E_PW, PH = E_PH;
    double srcT = bm->isImage ? 0 : (c->rev ? c->out - loc * c->speed : c->in + loc * c->speed);
    if (srcT < 0) srcT = 0;
    // katman dikdörtgeni (önizleme karesi pikselleri), kare içine kırpılmış
    int ow = (int)(PW * o->scale / 100.0) & ~1; if (ow < 2) ow = 2;
    int oh = (om->w > 0 && om->h > 0) ? (int)((double)ow * om->h / om->w) & ~1 : ow * 9 / 16;
    int cx = (int)(PW * o->x / 100.0) - ow / 2, cy = (int)(PH * o->y / 100.0) - oh / 2;
    int x0 = cx < 0 ? 0 : cx, y0 = cy < 0 ? 0 : cy, x1 = cx + ow > PW ? PW : cx + ow, y1 = cy + oh > PH ? PH : cy + oh;
    int cw = (x1 - x0) & ~1, ch = (y1 - y0) & ~1;
    if (cw < 4 || ch < 4) { KeyHide(); return; }
    char vc[4096]; BuildVChain(i, PW, PH, bm->isImage ? 0 : c->in - srcT, c->out - c->in, vc, sizeof vc, "k");
    char kc[200]; KeyChain(o, kc, sizeof kc);
    char op[64] = ""; if (o->op < 100) snprintf(op, sizeof op, ",colorchannelmixer=aa=%.3f", o->op / 100.0);
    char fg[6000];
    snprintf(fg, sizeof fg, "[0:v]%s[kb];[1:v]scale=%d:%d%s,format=yuva420p%s[ko];[kb][ko]overlay=x=%d:y=%d,crop=%d:%d:%d:%d,format=bgr24",
             vc, ow, oh, kc, op, cx, cy, cw, ch, x0, y0);
    double ovT = om->isImage ? 0 : o->in + (playhead - o->start); if (ovT < 0) ovT = 0;
    int slot = (K_reqSlot + 1) & 1;
    wchar_t *wfg = FromUtf8(fg); if (!wfg) return;
    size_t cap = wcslen(wfg) + MAX_PATH * 5 + 512; wchar_t *cmd = (wchar_t *)malloc(cap * sizeof(wchar_t));
    if (!cmd) { free(wfg); return; }
    char s0[32], s1[32]; Fmt(srcT, s0); Fmt(ovT, s1);
    wchar_t ws0[32], ws1[32]; MultiByteToWideChar(CP_UTF8, 0, s0, -1, ws0, 32); MultiByteToWideChar(CP_UTF8, 0, s1, -1, ws1, 32);
    swprintf(cmd, cap, L"\"%ls\\ffmpeg.exe\" -v error %ls%ls -i \"%ls\" %ls%ls -i \"%ls\" -filter_complex \"%ls\" -frames:v 1 -y \"%ls\"",
             g_tools, bm->isImage ? L"" : L"-ss ", bm->isImage ? L"" : ws0, bm->path, om->isImage ? L"" : L"-ss ", om->isImage ? L"" : ws1, om->path, wfg, K_file[slot]);
    free(wfg);
    RECT cr; GetClientRect(E_video, &cr);
    EnterCriticalSection(&K_cs);
    SetRect(&K_reqRect, x0 * cr.right / PW, y0 * cr.bottom / PH, x1 * cr.right / PW, y1 * cr.bottom / PH);
    free(K_cmd); K_cmd = cmd; K_reqSlot = slot; K_reqK = k; K_reqGen = InterlockedIncrement(&K_gen);
    LeaveCriticalSection(&K_cs);
    { char t[200]; char *u = ToUtf8(cmd); snprintf(t, sizeof t, "KEY req gen=%ld %.150s", (long)K_reqGen, u ? u : ""); free(u); TestLog(t); }
    SetEvent(K_ev);
}
// oynatırken katman mpv'sinde de arka planı kaldır (saydam yerler siyah görünür; duraklatınca gerçek görüntü gelir)
static void OvlKeyVf(int k) {
    char want[240] = "";
    if (k >= 0 && T.o[k].key) { char kc[200]; KeyChain(&T.o[k], kc, sizeof kc); snprintf(want, sizeof want, "lavfi=[format=yuva420p,%s,format=yuva420p,premultiply=inplace=1,format=yuv420p]", kc + 1); }
    if (strcmp(want, K_vfcur) && E_ovm) { MpvSetH(E_ovm, "vf", want); lstrcpynA(K_vfcur, want, sizeof K_vfcur); }
}
static void SyncOvl(BOOL hard) {
    if (E_eng) return;
    int k = OvlAt(playhead);
    if (k < 0) { KeyHide(); K_showing = 0; if (E_curOv != -1) { ShowWindow(E_ovw, SW_HIDE); if (E_ovm) MpvSetH(E_ovm, "pause", "yes"); E_curOv = -1; } return; }
    EnsureOvl(); if (!E_ovm) return;
    if (K_showing) { if (E_playing || hard || k != K_showK) { K_showing = 0; E_curOv = -2; } else return; }   // birleşik kare gösteriliyor, dokunma
    OvlKeyVf(k);
    OClip *o = &T.o[k]; Media *m = &M[o->m];
    RECT cr; GetClientRect(E_video, &cr);
    int ow = cr.right * o->scale / 100; if (ow < 8) ow = 8;
    int oh = (m->w > 0 && m->h > 0) ? ow * m->h / m->w : ow * 9 / 16;
    int cx = cr.right * o->x / 100, cy = cr.bottom * o->y / 100;
    SetWindowPos(E_ovw, HWND_TOP, cx - ow / 2, cy - oh / 2, ow, oh, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    double want = o->in + (playhead - o->start);
    if (k != E_curOv) {
        char *u = ToUtf8(m->path), opt[160], s[32];
        Fmt(want, s);
        if (m->isImage) snprintf(opt, sizeof(opt), "image-display-duration=inf");
        else snprintf(opt, sizeof(opt), "start=%s", s);
        MpvCmdH(E_ovm, "loadfile", u, "replace", "-1", opt);
        free(u); E_curOv = k;
    } else if (hard && !m->isImage) { char s[32]; Fmt(want, s); MpvCmdH(E_ovm, "seek", s, "absolute+exact", NULL, NULL); }
    char v[16]; snprintf(v, sizeof(v), "%d", m->hasAudio ? (int)(o->vol * 100 + 0.5) : 0); MpvSetH(E_ovm, "volume", v);
    MpvSetH(E_ovm, "pause", E_playing ? "no" : "yes");
    KeyRequest(k);
}
static void SyncMusic(void) {
    if (E_eng) return;
    if (!E_mus) return;
    int j = -1;
    for (int k = 0; k < T.na; k++) if (playhead >= T.a[k].start && playhead < T.a[k].start + SpDur(2, k)) { j = k; break; }
    if (!E_playing || j < 0) { MpvSetH(E_mus, "pause", "yes"); if (j < 0) E_curMus = -1; return; }
    AClip *a = &T.a[j];
    double want = a->in + (playhead - a->start);
    if (j != E_curMus) {
        char *u = ToUtf8(M[a->m].path), opt[160], s[32], e[32];
        Fmt(want, s); Fmt(a->out, e);
        snprintf(opt, sizeof(opt), "start=%s,end=%s", s, e);
        MpvCmdH(E_mus, "loadfile", u, "replace", "-1", opt);
        free(u);
        E_curMus = j;
    }
    char v[16]; snprintf(v, sizeof(v), "%d", (int)(a->vol * 100 + 0.5)); MpvSetH(E_mus, "volume", v);
    MpvSetH(E_mus, "pause", "no");
}
static void InvalTime(void) {
    InvalidateRect(E_tl, NULL, FALSE);
    RECT r = E_areaR; r.top = r.bottom - S(30); InvalidateRect(g_hwnd, &r, FALSE);
}
static void KfPanelRefresh(void);
static void SeekTo(double t) {
    double end = TimelineEnd();
    if (t < 0) t = 0; if (t > end) t = end;
    playhead = t;
    KfPanelRefresh();
    if (E_eng) { if (E_previewDirty) RebuildPreview(); else EngSeek(t); InvalTime(); return; }
    if (E_previewDirty) RebuildPreview();
    UpdateOverlay();
    InvalTime();
    SyncOvl(TRUE);
    E_curMus = -2;
    if (!E_mpv || !T.nv) return;
    double tv = t; if (tv > TotalDur()) tv = TotalDur();
    double loc; int i = ClipAt(tv, &loc);
    if (i < 0) return;
    VClip *c = &T.v[i];
    double src = M[c->m].isImage ? loc : c->in + loc * c->speed;   // mpv ileri oynatır (ters klipler önizlemede düz görünür)
    char a[32]; Fmt(src, a);
    // mpv aynı sıradaki dosyaya "geç" denince dosyayı yeniden açmaz (FILE_LOADED gelmez); bu durumda doğrudan sar.
    // Yoksa bekleyen konum hiç temizlenmez ve oynatırken zaman göstergesi/kırmızı çizgi ilerlemez.
    int64_t cur = -1;
    if (i != E_plpos && !E_loadPending && MpvGetIntH(E_mpv, "playlist-pos", &cur) && cur == i) E_plpos = i;
    if (i == E_plpos) { E_pendingLocal = -1; MpvCmdH(E_mpv, "seek", a, "absolute+exact", NULL, NULL); }
    else { E_pendingLocal = src; char b[16]; snprintf(b, sizeof(b), "%d", i); MpvSetH(E_mpv, "playlist-pos", b); }
}
static void SetPlayBtn(void) { SetWindowTextW(E_b[4], E_playing ? TR(L"  Duraklat") : TR(L"  Oynat")); InvalidateRect(E_b[4], NULL, FALSE); }
static void PlayPause(void) {
    if (!T.nv) return;
    if (E_eng) {
        if (E_previewDirty) RebuildPreview();
        if (!E_playing && playhead >= TimelineEnd() - 0.05) SeekTo(0);
        E_playing = !E_playing;
        EngPlay(E_playing);
        SetPlayBtn();
        if (E_playing) SetTimer(E_video, 2, 40, NULL); else { KillTimer(E_video, 2); SeekTo(EngPos()); }
        return;
    }
    if (E_previewDirty) { RebuildPreview(); SeekTo(playhead); }
    if (!E_playing && playhead >= TotalDur() - 0.05) SeekTo(0);
    E_playing = !E_playing;
    MpvSetH(E_mpv, "pause", E_playing ? "no" : "yes");
    SetPlayBtn();
    E_curMus = -2;
    SyncMusic(); SyncOvl(FALSE);
    if (E_playing) SetTimer(g_hwnd, TIMER_ED, 150, NULL); else KillTimer(g_hwnd, TIMER_ED);
}
void EdOnMpv(void) {
    while (E_mpv) {
        mpv_event *e = MpvWaitH(E_mpv);
        if (e->event_id == MPV_EVENT_NONE || e->event_id == MPV_EVENT_SHUTDOWN) break;
        if (e->event_id == MPV_EVENT_HOOK) {
            mpv_event_hook *hk = (mpv_event_hook *)e->data;
            int64_t pos = -1;
            if (MpvGetIntH(E_mpv, "playlist-pos", &pos) && pos >= 0 && pos < T.nv) ApplyClipFilters((int)pos);
            MpvHookContinueH(E_mpv, hk->id);
        } else if (e->event_id == MPV_EVENT_FILE_LOADED) {
            // aynı sıra numarası tekrar yüklenince playlist-pos değişim bildirimi gelmez; sırayı buradan al
            E_loadPending = 0;
            int64_t q = -1; if (MpvGetIntH(E_mpv, "playlist-pos", &q) && q >= 0) E_plpos = (int)q;
            if (E_pendingLocal >= 0) {
                char a[32]; Fmt(E_pendingLocal, a);
                MpvCmdH(E_mpv, "seek", a, "absolute+exact", NULL, NULL);
                E_pendingLocal = -1;
            }
        } else if (e->event_id == MPV_EVENT_PROPERTY_CHANGE) {
            mpv_event_property *p = (mpv_event_property *)e->data;
            if (!p->data) continue;
            if (e->reply_userdata == 1) {
                E_time = *(double *)p->data;
                if (E_plpos >= 0 && E_plpos < T.nv && E_pendingLocal < 0 && E_playing) {
                    VClip *c = &T.v[E_plpos];
                    double loc = M[c->m].isImage ? E_time : (E_time - c->in) / c->speed;
                    double t = VStart(E_plpos) + loc;
                    if (t >= 0) { playhead = t; UpdateOverlay(); InvalTime(); }
                }
            } else if (e->reply_userdata == 2) E_plpos = (int)*(int64_t *)p->data;
            else if (e->reply_userdata == 4 && *(int *)p->data && E_playing && E_plpos == T.nv - 1) {
                E_playing = 0; MpvSetH(E_mpv, "pause", "yes"); SetPlayBtn();
                KillTimer(g_hwnd, TIMER_ED); SyncMusic(); SyncOvl(FALSE);
            }
        }
    }
}
void EdOnTimer(void) { if (E_playing) { SyncMusic(); SyncOvl(FALSE); } }

// ---------- düzenleme işlemleri ----------
static void Relayout(void) { RECT old = E_areaR, cr; GetClientRect(g_hwnd, &cr); if (cr.right) EdLayout(cr.right, cr.bottom); InvalidateRect(g_hwnd, &E_areaR, FALSE); if (!EqualRect(&old, &E_areaR)) { InvalidateRect(g_hwnd, &old, TRUE); RedrawWindow(g_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN); } }
static void FitZoom(void) {
    RECT r; GetClientRect(E_tl, &r);
    double tot = TimelineEnd();
    int w = r.right - S(96) - S(24);
    if (tot > 0.5 && w > 50) pxps = w / tot; else pxps = 40;
    if (pxps > 400) pxps = 400;
    scrollT = 0;
    InvalidateRect(E_tl, NULL, FALSE);
}
void EdAddFile(const wchar_t *path) {
    int mi = Probe(path);
    if (mi < 0) { wchar_t t[MAX_PATH + 64]; wsprintfW(t, TR(L"Bu dosya açılamadı:\n%s"), path); Msg(NULL, t, MB_ICONWARNING); return; }
    if (!M[mi].w) { Msg(NULL, TR(L"Bu dosyada görüntü yok. Ses dosyalarını \"Müzik\" ile ekleyebilirsin."), MB_ICONINFORMATION); return; }
    if (T.nv >= MAXV) return;
    PushUndo();
    BOOL first = (T.nv == 0);
    DefaultV(&T.v[T.nv], mi); T.nv++;
    selType = 1; selIdx = T.nv - 1;
    FitZoom();
    Changed(); UpdateProps();
    if (first) Relayout();
}
static void AddMusicFile(const wchar_t *path) {
    int mi = Probe(path);
    if (mi < 0 || !M[mi].hasAudio) { Msg(NULL, TR(L"Bu dosyada ses yok ya da açılamadı."), MB_ICONWARNING); return; }
    if (T.na >= MAXA) return;
    PushUndo();
    AClip c = { mi, 0, M[mi].dur, playhead, 0.6, 1, 1 };
    double tot = TotalDur();
    if (tot > 0 && playhead + (c.out - c.in) > tot && tot - playhead > 1) c.out = c.in + (tot - playhead);
    T.a[T.na++] = c;
    selType = 2; selIdx = T.na - 1;
    Changed(); UpdateProps();
}
static void AddOverlayFile(const wchar_t *path) {
    int mi = Probe(path);
    if (mi < 0 || !M[mi].w) { Msg(NULL, TR(L"Bu dosya katman olarak eklenemedi (görüntü yok ya da açılamadı)."), MB_ICONWARNING); return; }
    if (T.no >= MAXO) return;
    PushUndo();
    OClip c; memset(&c, 0, sizeof(c));
    c.m = mi; c.in = 0; c.out = M[mi].isImage ? 5 : M[mi].dur; c.start = playhead; c.vol = 0;
    c.x = 78; c.y = 22; c.scale = 30; c.op = 100; c.ksim = 25;
    double tot = TotalDur();
    if (!M[mi].isImage && tot > 0 && playhead + (c.out - c.in) > tot && tot - playhead > 1) c.out = c.in + (tot - playhead);
    if (M[mi].isImage && tot > playhead + 1) c.out = tot - playhead;
    T.o[T.no++] = c;
    selType = 4; selIdx = T.no - 1;
    Changed(); UpdateProps(); SeekTo(playhead);
}
static void AddText(void) {
    if (T.nt >= MAXT) return;
    PushUndo();
    TClip c; memset(&c, 0, sizeof(c));
    lstrcpyW(c.text, TR(L"Yazınızı buraya girin"));
    c.start = playhead; c.dur = 4; c.size = 7; c.color = 0; c.pos = 7; c.box = 1; c.font = 0; c.anim = 1;
    T.t[T.nt++] = c;
    selType = 3; selIdx = T.nt - 1;
    Changed(); UpdateProps(); UpdateOverlay();
}
static void OpenFiles(int kind) {   // 0 video/foto, 1 müzik, 2 katman
    static wchar_t buf[32768];
    buf[0] = 0;
    OPENFILENAMEW of; memset(&of, 0, sizeof(of));
    of.lStructSize = sizeof(of); of.hwndOwner = g_hwnd;
    of.lpstrFilter = kind == 1 ? TR(L"Ses ve video dosyaları\0*.mp3;*.m4a;*.wav;*.flac;*.ogg;*.opus;*.aac;*.mp4;*.mkv;*.webm;*.mov\0Tüm dosyalar\0*.*\0\0")
                               : TR(L"Video ve fotoğraflar\0*.mp4;*.mkv;*.webm;*.mov;*.m4v;*.avi;*.jpg;*.jpeg;*.png;*.bmp;*.webp\0Tüm dosyalar\0*.*\0\0");
    of.lpstrFile = buf; of.nMaxFile = 32768; of.lpstrInitialDir = g_root;
    of.lpstrTitle = kind == 1 ? TR(L"Müzik ekle") : kind == 2 ? TR(L"Katman ekle (logo, resim ya da küçük video)") : TR(L"Video veya fotoğraf ekle");
    of.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST;
    if (!GetOpenFileNameW(&of)) return;
    wchar_t *dir = buf, *p = buf + wcslen(buf) + 1;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    void (*fn)(const wchar_t *) = kind == 1 ? AddMusicFile : kind == 2 ? AddOverlayFile : EdAddFile;
    if (!*p) fn(dir);
    else for (; *p; p += wcslen(p) + 1) { wchar_t full[MAX_PATH]; PathJoin(full, dir, p); fn(full); }
}
static void Split(void) {
    if ((selType == 2 || selType == 4) && selIdx >= 0) {
        int n = selType == 2 ? T.na : T.no, mx = selType == 2 ? MAXA : MAXO;
        double s = SpStart(selType, selIdx), loc = playhead - s;
        if (loc > 0.1 && loc < SpDur(selType, selIdx) - 0.1 && n < mx) {
            PushUndo();
            if (selType == 2) { AClip b = T.a[selIdx]; b.in += loc; b.start = playhead; T.a[selIdx].out = T.a[selIdx].in + loc; T.a[selIdx].fout = 0; b.fin = 0; T.a[T.na++] = b; }
            else { OClip b = T.o[selIdx]; b.in += loc; b.start = playhead; T.o[selIdx].out = T.o[selIdx].in + loc; T.o[selIdx].fout = 0; b.fin = 0; KfSplit(T.o[selIdx].kf, &T.o[selIdx].nkf, b.kf, &b.nkf, loc); T.o[T.no++] = b; }
            Changed(); return;
        }
    }
    if (selType == 3 && selIdx >= 0) {
        TClip *t = &T.t[selIdx]; double loc = playhead - t->start;
        if (loc > 0.1 && loc < t->dur - 0.1 && T.nt < MAXT) {
            PushUndo(); t = &T.t[selIdx];
            TClip b = *t; b.start = playhead; b.dur = t->dur - loc; t->dur = loc;
            T.t[T.nt++] = b; Changed(); return;
        }
    }
    double loc; int i = ClipAt(playhead, &loc);
    if (i < 0 || loc < 0.1 || loc > VEff(i) - 0.1 || T.nv >= MAXV) { SetStatusText(TR(L"Bölmek için kırmızı çizgiyi bir klibin ortasına getir.")); return; }
    PushUndo();
    VClip b = T.v[i];
    VClip *a = &T.v[i];
    if (a->kb == 3) {   // anahtar kare: bölünen noktadaki ara değer, ilk parçanın sonu ve ikinci parçanın başı olur
        double d = VEff(i), f = d > 0 ? loc / d : 0.5; if (a->ease) f = f * f * (3 - 2 * f);
        int mz = a->zoom + (int)floor((a->zoom2 - a->zoom) * f + 0.5), mx = a->panx + (int)floor((a->panx2 - a->panx) * f + 0.5), my = a->pany + (int)floor((a->pany2 - a->pany) * f + 0.5);
        a->zoom2 = mz; a->panx2 = mx; a->pany2 = my; b.zoom = mz; b.panx = mx; b.pany = my;
    }
    if (M[a->m].isImage) { b.in = a->in + loc; a->out = a->in + loc; }
    else if (a->rev) { double cut = a->out - loc * a->speed; b.out = cut; a->in = cut; }   // ters klipte ilk parça kaynağın sonudur
    else { double cut = a->in + loc * a->speed; b.in = cut; a->out = cut; }
    a->fout = 0; a->trans = 0; b.fin = 0;
    if (a->kb) b.kb = a->kb;
    KfSplit(a->kf, &a->nkf, b.kf, &b.nkf, loc);
    memmove(&T.v[i + 2], &T.v[i + 1], sizeof(VClip) * (T.nv - i - 1));
    T.v[i + 1] = b; T.nv++;
    selType = 1; selIdx = i + 1;
    Changed(); UpdateProps();
}
static void DeleteSel(void) {
    if (selType == 1 && selIdx >= 0 && selIdx < T.nv) { PushUndo(); memmove(&T.v[selIdx], &T.v[selIdx + 1], sizeof(VClip) * (T.nv - selIdx - 1)); T.nv--; }
    else if (selType == 2 && selIdx >= 0 && selIdx < T.na) { PushUndo(); memmove(&T.a[selIdx], &T.a[selIdx + 1], sizeof(AClip) * (T.na - selIdx - 1)); T.na--; }
    else if (selType == 3 && selIdx >= 0 && selIdx < T.nt) { PushUndo(); memmove(&T.t[selIdx], &T.t[selIdx + 1], sizeof(TClip) * (T.nt - selIdx - 1)); T.nt--; }
    else if (selType == 4 && selIdx >= 0 && selIdx < T.no) { PushUndo(); memmove(&T.o[selIdx], &T.o[selIdx + 1], sizeof(OClip) * (T.no - selIdx - 1)); T.no--; }
    else { SetStatusText(TR(L"Silmek için önce zaman çizelgesinde bir klibe tıkla.")); return; }
    selType = 0; selIdx = -1;
    double tot = TimelineEnd(); if (playhead > tot) playhead = tot;
    Changed(); UpdateProps(); UpdateOverlay(); SyncOvl(TRUE);
}
// kopyala / yapıştır / çoğalt
static int CB_type = 0; static VClip CB_v; static AClip CB_a; static TClip CB_t; static OClip CB_o;
static void CopySel(void) {
    if (selType == 1 && selIdx >= 0) CB_v = T.v[selIdx]; else if (selType == 2 && selIdx >= 0) CB_a = T.a[selIdx];
    else if (selType == 3 && selIdx >= 0) CB_t = T.t[selIdx]; else if (selType == 4 && selIdx >= 0) CB_o = T.o[selIdx]; else return;
    CB_type = selType; SetStatusText(TR(L"Klip kopyalandı. Yapıştırmak için Ctrl+V."));
}
static void Paste(void) {
    if (!CB_type) return;
    PushUndo();
    if (CB_type == 1 && T.nv < MAXV) {
        double loc; int i = ClipAt(playhead, &loc);
        int at = (i < 0) ? T.nv : (loc > VEff(i) / 2 ? i + 1 : i);
        memmove(&T.v[at + 1], &T.v[at], sizeof(VClip) * (T.nv - at)); T.v[at] = CB_v; T.nv++; selType = 1; selIdx = at;
    } else if (CB_type == 2 && T.na < MAXA) { AClip c = CB_a; c.start = playhead; T.a[T.na++] = c; selType = 2; selIdx = T.na - 1; }
    else if (CB_type == 3 && T.nt < MAXT) { TClip c = CB_t; c.start = playhead; T.t[T.nt++] = c; selType = 3; selIdx = T.nt - 1; }
    else if (CB_type == 4 && T.no < MAXO) { OClip c = CB_o; c.start = playhead; T.o[T.no++] = c; selType = 4; selIdx = T.no - 1; }
    else { nU--; return; }
    Changed(); UpdateProps(); SeekTo(playhead);
}
static void Duplicate(void) {
    if (!selType || selIdx < 0) return;
    int keep = CB_type; VClip v = CB_v; AClip a = CB_a; TClip t = CB_t; OClip o = CB_o;
    CopySel();
    if (selType == 1) { PushUndo(); memmove(&T.v[selIdx + 2], &T.v[selIdx + 1], sizeof(VClip) * (T.nv - selIdx - 1)); T.v[selIdx + 1] = T.v[selIdx]; T.nv++; selIdx++; Changed(); UpdateProps(); }
    else { double old = playhead; playhead = SpStart(selType, selIdx) + SpDur(selType, selIdx); Paste(); playhead = old; }
    CB_type = keep; CB_v = v; CB_a = a; CB_t = t; CB_o = o;
}
static void ToggleMarker(void) {
    PushUndo();
    for (int i = 0; i < T.nmk; i++) if (fabs(T.mk[i] - playhead) < 0.15) { memmove(&T.mk[i], &T.mk[i + 1], sizeof(double) * (T.nmk - i - 1)); T.nmk--; Changed(); return; }
    if (T.nmk < MAXMK) T.mk[T.nmk++] = playhead;
    Changed();
}
// sesi ayrı parçaya al: videonun sesi müzik izine taşınır, klip sessize alınır
static void DetachAudio(void) {
    if (selType != 1 || selIdx < 0) return;
    VClip *c = &T.v[selIdx];
    if (!M[c->m].hasAudio || M[c->m].isImage) { Msg(NULL, TR(L"Bu klipte ses yok."), MB_ICONINFORMATION); return; }
    if (fabs(c->speed - 1) > 1e-3 || c->rev) { Msg(NULL, TR(L"Hızı değiştirilmiş ya da ters oynatılan kliplerin sesi ayrılamaz. Önce hızı 1x yap."), MB_ICONINFORMATION); return; }
    if (T.na >= MAXA) return;
    PushUndo(); c = &T.v[selIdx];
    AClip a = { c->m, c->in, c->out, VStart(selIdx), c->mute ? 0 : c->vol, c->fin, c->fout };
    T.a[T.na++] = a; c->mute = 1;
    Changed(); UpdateProps();
    SetStatusText(TR(L"Ses ayrıldı: artık müzik izinde ayrı olarak kırpabilir, taşıyabilirsin."));
}
// kareyi dondur: kırmızı çizgideki kare, 2 saniyelik fotoğraf klibi olarak araya eklenir
static void FreezeFrame(void) {
    double loc; int i = ClipAt(playhead, &loc);
    if (i < 0) return;
    VClip *c = &T.v[i];
    if (M[c->m].isImage) { Msg(NULL, TR(L"Fotoğraf kliplerinde kare dondurmaya gerek yok; süresini uzatman yeterli."), MB_ICONINFORMATION); return; }
    double src = SrcTime(i, loc);
    SHCreateDirectoryExW(NULL, E_cache, NULL);
    wchar_t png[MAX_PATH], nm[64]; wsprintfW(nm, L"kare_%u.png", GetTickCount()); PathJoin(png, E_cache, nm);
    char s[32]; Fmt(src, s);
    static wchar_t cmd[MAX_PATH * 3];
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -y -ss %S -i \"%s\" -frames:v 1 \"%s\"", g_tools, s, M[c->m].path, png);
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    char *o = RunCapture(cmd, g_tools, 30000); free(o);
    if (!FileExists(png)) { Msg(NULL, TR(L"Kare alınamadı."), MB_ICONWARNING); return; }
    int mi = Probe(png); if (mi < 0) return;
    if (T.nv + 2 > MAXV) return;
    PushUndo();
    c = &T.v[i];
    VClip f = *c; f.m = mi; f.in = 0; f.out = 2; f.speed = 1; f.rev = 0; f.kb = 0; f.fin = f.fout = 0; f.trans = 0; f.mute = 1; f.zoom = c->zoom;
    int at;
    if (loc < 0.05) at = i;
    else if (loc > VEff(i) - 0.05) at = i + 1;
    else {   // klibi böl
        VClip b = *c;
        if (c->rev) { double cut = c->out - loc * c->speed; b.out = cut; c->in = cut; } else { double cut = c->in + loc * c->speed; b.in = cut; c->out = cut; }
        c->fout = 0; c->trans = 0; b.fin = 0;
        memmove(&T.v[i + 2], &T.v[i + 1], sizeof(VClip) * (T.nv - i - 1)); T.v[i + 1] = b; T.nv++;
        at = i + 1;
    }
    memmove(&T.v[at + 1], &T.v[at], sizeof(VClip) * (T.nv - at)); T.v[at] = f; T.nv++;
    selType = 1; selIdx = at;
    Changed(); UpdateProps(); SeekTo(playhead);
}

// ---------- zaman çizelgesi ----------
#define GUT S(96)
#define RULER_H S(24)
#define NEWROW_H S(9)   // her şeridin dış kenarındaki ince "yeni iz" bandı: parçayı buraya sürükleyince yeni iz açılır
// Şerit düzeni (yukarıdan aşağı): yeni yazı izi bandı, yazı izleri (üstte en yüksek numara), katman bandı, katman izleri, video, müzik izleri, yeni müzik izi bandı
static int G_rows[5], G_rowH[5], G_y0[5];   // [2] müzik, [3] yazı, [4] katman
static int G_vy, G_total;
static void TLGeom(void) {
    int base[5] = { 0, 0, S(44), S(34), S(40) }, multi[5] = { 0, 0, S(34), S(28), S(32) };
    for (int t = 2; t <= 4; t++) { G_rows[t] = TrkRows(t); G_rowH[t] = G_rows[t] > 1 ? multi[t] : base[t]; }
    int y = RULER_H + S(2);
    G_y0[3] = y + NEWROW_H; y = G_y0[3] + G_rows[3] * G_rowH[3] + S(3);
    G_y0[4] = y + NEWROW_H; y = G_y0[4] + G_rows[4] * G_rowH[4] + S(5);
    G_vy = y; y += S(68) + S(5);
    G_y0[2] = y; y += G_rows[2] * G_rowH[2] + NEWROW_H + S(4);
    G_total = y;
}
static int TLTotalH(void) { TLGeom(); return G_total; }
// izin y konumu: yazı ve katmanda yüksek numara üstte, müzikte aşağı doğru
static int RowY(int t, int r) { return t == 2 ? G_y0[2] + r * G_rowH[2] : G_y0[t] + (G_rows[t] - 1 - r) * G_rowH[t]; }
// y hangi ize denk geliyor: -1 değil; G_rows[t] = yeni iz bandı; -2 şerit dışında
static int RowAt(int t, int y) {
    int top = G_y0[t] - (t == 2 ? 0 : NEWROW_H), bot = G_y0[t] + G_rows[t] * G_rowH[t] + (t == 2 ? NEWROW_H : 0);
    if (y < top - S(2) || y >= bot + S(2)) return -2;
    if (t == 2) { int r = (y - G_y0[2]) / G_rowH[2]; if (y < G_y0[2]) r = 0; return r > G_rows[2] ? G_rows[2] : r; }
    if (y < G_y0[t]) return G_rows[t];
    int r = G_rows[t] - 1 - (y - G_y0[t]) / G_rowH[t]; return r < 0 ? 0 : r;
}
#define VT_Y G_vy
#define VT_H S(68)
#define TL_TOTAL_H TLTotalH()
static int TX(double t) { return GUT + (int)((t - scrollT) * pxps); }
static double XT(int x) { return scrollT + (x - GUT) / pxps; }
enum { D_NONE, D_SCRUB, D_VMOVE, D_VTRIML, D_VTRIMR, D_SMOVE, D_STRIML, D_STRIMR };
static int dMode = D_NONE, dType = 0, dIdx = -1, dInsert = -1, dStartX, dRowHot = -1, dStartY; static double dOrig, dOrig2, dOrig3; static BOOL dPushed;

static double Snap(double t, int exceptType, int exceptIdx) {
    if (!E_snap) return t;
    double best = t, bd = S(8) / pxps;
    double cand[MAXV + MAXMK + MAXA * 2 + MAXO * 2 + MAXT * 2 + 4]; int nc = 0;
    cand[nc++] = 0; cand[nc++] = playhead; cand[nc++] = TotalDur();
    for (int i = 1; i < T.nv; i++) cand[nc++] = VStart(i);
    for (int i = 0; i < T.nmk; i++) cand[nc++] = T.mk[i];
    for (int ty = 2; ty <= 4; ty++) {
        int n = ty == 2 ? T.na : ty == 3 ? T.nt : T.no;
        for (int j = 0; j < n; j++) if (!(ty == exceptType && j == exceptIdx)) { cand[nc++] = SpStart(ty, j); cand[nc++] = SpStart(ty, j) + SpDur(ty, j); }
    }
    for (int i = 0; i < nc; i++) if (fabs(cand[i] - t) < bd) { bd = fabs(cand[i] - t); best = cand[i]; }
    return best;
}
static void ClipRectV(int i, RECT *r) { r->left = TX(VStart(i)) + 1; r->right = TX(VStart(i) + VEff(i)) - 1; r->top = VT_Y + S(3); r->bottom = VT_Y + VT_H - S(3); }
static void SpanRect(int ty, int j, RECT *r) {
    int y = RowY(ty, *SpTrk(ty, j)), h = G_rowH[ty];
    r->left = TX(SpStart(ty, j)) + 1; r->right = TX(SpStart(ty, j) + SpDur(ty, j)) - 1; r->top = y + S(3); r->bottom = y + h - S(3);
}
static void Frame2(HDC dc, RECT *r, COLORREF c) {
    HBRUSH w = CreateSolidBrush(c); FrameRect(dc, r, w); RECT b = *r; InflateRect(&b, -1, -1); FrameRect(dc, &b, w); DeleteObject(w);
}
static void Handles(HDC dc, RECT *r) {
    RECT hl = { r->left, r->top, r->left + S(5), r->bottom }, hr = { r->right - S(5), r->top, r->right, r->bottom };
    FillRectC(dc, &hl, C_WHITE); FillRectC(dc, &hr, C_WHITE);
}
// film şeridini bir alana kaydırarak döşer; srcAt(x) o x için kaynak zamanını verir
typedef double (*SrcAtFn)(int x, void *ctx);
static void DrawStrip(HDC dc, HDC sdc, Media *m, RECT *area, SrcAtFn fn, void *ctx) {
    if (!m->strip || m->stripN <= 0) return;
    int th = area->bottom - area->top; if (th <= 2) return;
    int tw = th * STRIP_W / STRIP_H;
    HGDIOBJ o = SelectObject(sdc, m->strip);
    SetStretchBltMode(dc, COLORONCOLOR);
    HRGN rg = CreateRectRgnIndirect(area); ExtSelectClipRgn(dc, rg, RGN_AND);
    for (int x = area->left; x < area->right; x += tw) {
        double src = fn(x + tw / 2, ctx);
        int idx = m->isImage ? 0 : (int)(src / m->stripStep + 0.5);
        if (idx < 0) idx = 0; if (idx >= m->stripN) idx = m->stripN - 1;
        StretchBlt(dc, x, area->top, tw, th, sdc, idx * STRIP_W, 0, STRIP_W, STRIP_H, SRCCOPY);
    }
    SelectObject(sdc, o);
    DeleteObject(rg);
    return;
}
static void DrawWave(HDC dc, Media *m, RECT *area, SrcAtFn fn, void *ctx, COLORREF col, BOOL center) {
    if (!m->peaks || m->npeaks <= 0) return;
    int h = area->bottom - area->top; if (h <= 2) return;
    HPEN pen = CreatePen(PS_SOLID, 1, col); HGDIOBJ op = SelectObject(dc, pen);
    int L = area->left < GUT ? GUT : area->left;
    double prev = fn(L, ctx);
    for (int x = L; x < area->right; x++) {
        double nx = fn(x + 1, ctx);
        int a = (int)(prev * PEAKS_PER_SEC), b = (int)(nx * PEAKS_PER_SEC);
        if (a > b) { int t = a; a = b; b = t; }
        if (b == a) b = a + 1;
        int mx = 0;
        for (int k = a; k < b && k < m->npeaks; k++) if (k >= 0 && m->peaks[k] > mx) mx = m->peaks[k];
        int ph = mx * h / 255; if (ph < 1 && mx) ph = 1;
        if (center) { int cy = (area->top + area->bottom) / 2; MoveToEx(dc, x, cy - ph / 2, NULL); LineTo(dc, x, cy + ph / 2 + 1); }
        else { MoveToEx(dc, x, area->bottom, NULL); LineTo(dc, x, area->bottom - ph); }
        prev = nx;
    }
    SelectObject(dc, op); DeleteObject(pen);
}
static double SrcAtV(int x, void *ctx) { int i = (int)(INT_PTR)ctx; double loc = (x - TX(VStart(i))) / pxps; if (loc < 0) loc = 0; return SrcTime(i, loc); }
static double SrcAtA(int x, void *ctx) { int j = (int)(INT_PTR)ctx; return T.a[j].in + (x - TX(T.a[j].start)) / pxps; }
static double SrcAtO(int x, void *ctx) { int j = (int)(INT_PTR)ctx; return T.o[j].in + (x - TX(T.o[j].start)) / pxps; }
static void LabelBand(HDC dc, RECT *r, const wchar_t *t, COLORREF band) {
    RECT b = { r->left, r->top, r->right, r->top + S(17) }; FillRectC(dc, &b, band);
    RECT tr = b; tr.left += S(7); tr.right -= S(4);
    SelectObject(dc, g_fTiny); SetTextColor(dc, C_WHITE);
    DrawTextW(dc, t, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
}
static void KfMarks(HDC dc, const KF *kf, int n, int x0, int y, const RECT *clip) {   // klip üstünde anahtar kare elmasları
    HBRUSH br = CreateSolidBrush(RGB(250, 200, 60)); HPEN pn = CreatePen(PS_SOLID, 1, RGB(40, 30, 0));
    HGDIOBJ o1 = SelectObject(dc, br), o2 = SelectObject(dc, pn);
    for (int i = 0; i < n; i++) {
        int x = x0 + (int)(kf[i].t * pxps); if (x < clip->left || x > clip->right) continue;
        POINT d[4] = { { x, y - S(5) }, { x + S(5), y }, { x, y + S(5) }, { x - S(5), y } }; Polygon(dc, d, 4);
    }
    SelectObject(dc, o1); SelectObject(dc, o2); DeleteObject(br); DeleteObject(pn);
}
static void PaintTL(HWND h) {
    PAINTSTRUCT ps; HDC dc0 = BeginPaint(h, &ps);
    RECT cr; GetClientRect(h, &cr);
    HDC dc = CreateCompatibleDC(dc0); HBITMAP bm = CreateCompatibleBitmap(dc0, cr.right, cr.bottom); HGDIOBJ obm = SelectObject(dc, bm);
    HDC sdc = CreateCompatibleDC(dc0);
    FillRectC(dc, &cr, C_PANEL);
    SetBkMode(dc, TRANSPARENT);
    RECT rr = { GUT, 0, cr.right, RULER_H }; FillRectC(dc, &rr, RGB(30, 30, 30));
    double steps[] = { 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 1200 }, step = 1200;
    for (int i = 0; i < 12; i++) if (steps[i] * pxps >= S(70)) { step = steps[i]; break; }
    double t0 = floor(scrollT / step) * step;
    SelectObject(dc, g_fTiny);
    for (double t = t0; TX(t) < cr.right; t += step) {
        int x = TX(t); if (x < GUT) continue;
        RECT tk = { x, RULER_H - S(7), x + 1, RULER_H }; FillRectC(dc, &tk, RGB(110, 110, 110));
        for (int q = 1; q < 5; q++) { int xs = TX(t + step * q / 5); RECT s2 = { xs, RULER_H - S(3), xs + 1, RULER_H }; FillRectC(dc, &s2, RGB(80, 80, 80)); }
        wchar_t lb[32]; FmtTime(t, lb); SetTextColor(dc, C_GRAY); TextOutW(dc, x + S(3), S(3), lb, (int)wcslen(lb));
    }
    TLGeom();
    struct { int y, h; wchar_t n[48]; wchar_t ic; } tr[1 + 3 * MAXTRK]; int ntr = 0;
    static const wchar_t *LN[5] = { 0, 0, L"Müzik", L"Yazı", L"Katman" }; static const wchar_t LI[5] = { 0, 0, 0xE8D6, 0xE8D2, 0xE81E };
    for (int t = 2; t <= 4; t++) for (int r = 0; r < G_rows[t]; r++) {
        tr[ntr].y = RowY(t, r); tr[ntr].h = G_rowH[t]; tr[ntr].ic = LI[t];
        if (G_rows[t] > 1) _snwprintf(tr[ntr].n, 47, L"%ls %d", TR(LN[t]), r + 1); else lstrcpynW(tr[ntr].n, TR(LN[t]), 48);
        ntr++;
    }
    tr[ntr].y = VT_Y; tr[ntr].h = VT_H; tr[ntr].ic = 0xE714; lstrcpyW(tr[ntr].n, TR(L"Video")); ntr++;
    for (int k = 0; k < ntr; k++) {
        RECT ir = { S(10), tr[k].y, S(30), tr[k].y + tr[k].h };
        DrawGlyph(dc, &ir, tr[k].ic, C_GRAY, g_fIcon);
        RECT l = { S(34), tr[k].y, GUT - S(6), tr[k].y + tr[k].h }, b = { GUT, tr[k].y + 1, cr.right, tr[k].y + tr[k].h - 1 };
        SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY); DrawTextW(dc, tr[k].n, -1, &l, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        FillRectC(dc, &b, RGB(34, 34, 34));
    }
    // yeni iz bantları: sürükleme sırasında vurgulanır
    for (int t = 2; t <= 4; t++) {
        int y = t == 2 ? G_y0[2] + G_rows[2] * G_rowH[2] : G_y0[t] - NEWROW_H;
        RECT b = { GUT, y + S(2), cr.right, y + NEWROW_H - S(2) };
        BOOL hot = (dMode == D_SMOVE && dType == t && dRowHot == G_rows[t]);
        FillRectC(dc, &b, hot ? RGB(90, 140, 220) : RGB(28, 28, 28));
        if (hot) { RECT l = { S(10), y - S(3), GUT - S(4), y + NEWROW_H + S(3) }; SelectObject(dc, g_fTiny); SetTextColor(dc, RGB(150, 190, 250)); DrawTextW(dc, TR(L"+ yeni iz"), -1, &l, DT_LEFT | DT_VCENTER | DT_SINGLELINE); }
    }
    HRGN clip = CreateRectRgn(GUT, 0, cr.right, cr.bottom); SelectClipRgn(dc, clip);
    // video
    for (int i = 0; i < T.nv; i++) {
        RECT r; ClipRectV(i, &r);
        if (r.right < GUT || r.left > cr.right) continue;
        VClip *c = &T.v[i]; Media *m = &M[c->m];
        BOOL sel = (selType == 1 && selIdx == i);
        FillRectC(dc, &r, M[c->m].isImage ? RGB(20, 80, 88) : RGB(28, 86, 44));
        RECT st = { r.left, r.top + S(17), r.right, r.bottom - (m->hasAudio && !m->isImage ? S(14) : 0) };
        SelectClipRgn(dc, clip);
        DrawStrip(dc, sdc, m, &st, SrcAtV, (void *)(INT_PTR)i);
        SelectClipRgn(dc, clip);
        if (m->hasAudio && !m->isImage) {
            RECT wa = { r.left, r.bottom - S(14), r.right, r.bottom }; FillRectC(dc, &wa, RGB(20, 48, 28));
            HRGN rg = CreateRectRgnIndirect(&wa); ExtSelectClipRgn(dc, rg, RGN_AND);
            DrawWave(dc, m, &wa, SrcAtV, (void *)(INT_PTR)i, c->mute ? RGB(90, 90, 90) : RGB(110, 210, 120), TRUE);
            SelectClipRgn(dc, clip); DeleteObject(rg);
        }
        wchar_t info[200], a[32]; FmtTime(VEff(i), a);
        wsprintfW(info, L"%.80s  ·  %s", m->name, a);
        if (fabs(c->speed - 1) > 0.001 && !m->isImage) { wchar_t s[24]; int sp = (int)(c->speed * 100 + 0.5); wsprintfW(s, TR(L"  ·  %d.%02dx"), sp / 100, sp % 100); wcscat(info, s); }
        if (c->rev) wcscat(info, TR(L"  ·  ters"));
        if (c->filter) { wcscat(info, L"  ·  "); wcscat(info, TR(FILTNAME[c->filter])); }
        LabelBand(dc, &r, info, sel ? RGB(40, 120, 60) : RGB(22, 66, 34));
        KfMarks(dc, c->kf, c->nkf, TX(VStart(i)), r.top + S(17), &r);
        double ov = Ov(i);
        if (ov > 0) {
            RECT o = { TX(VStart(i) + VEff(i) - ov), r.top + S(17), r.right + 2, r.bottom };
            HBRUSH hb = CreateHatchBrush(HS_BDIAGONAL, RGB(230, 230, 230)); SetBkColor(dc, RGB(60, 60, 60)); SetBkMode(dc, OPAQUE);
            FillRect(dc, &o, hb); DeleteObject(hb); SetBkMode(dc, TRANSPARENT);
        }
        if (sel) { Frame2(dc, &r, C_WHITE); Handles(dc, &r); }
        else { HBRUSH fb = CreateSolidBrush(RGB(16, 16, 16)); FrameRect(dc, &r, fb); DeleteObject(fb); }
    }
    if (dMode == D_VMOVE && dInsert >= 0 && T.nv) {
        int x = dInsert < T.nv ? TX(VStart(dInsert)) : TX(TotalDur());
        RECT ins = { x - S(2), VT_Y, x + S(2), VT_Y + VT_H }; FillRectC(dc, &ins, C_WHITE);
    }
    // müzik
    for (int j = 0; j < T.na; j++) {
        RECT r; SpanRect(2, j, &r);
        if (r.right < GUT || r.left > cr.right) continue;
        BOOL sel = (selType == 2 && selIdx == j);
        FillRectC(dc, &r, RGB(110, 42, 42));
        RECT wa = { r.left, r.top + S(16), r.right, r.bottom - S(2) };
        HRGN rg = CreateRectRgnIndirect(&r); ExtSelectClipRgn(dc, rg, RGN_AND);
        DrawWave(dc, &M[T.a[j].m], &wa, SrcAtA, (void *)(INT_PTR)j, RGB(240, 150, 150), TRUE);
        SelectClipRgn(dc, clip); DeleteObject(rg);
        wchar_t t[200]; wsprintfW(t, L"%.120s  ·  %%%d", M[T.a[j].m].name, (int)(T.a[j].vol * 100 + 0.5));
        RECT lb = r; LabelBand(dc, &lb, t, sel ? RGB(150, 60, 60) : RGB(84, 32, 32));
        if (sel) { Frame2(dc, &r, C_WHITE); Handles(dc, &r); }
    }
    // katman
    for (int j = 0; j < T.no; j++) {
        RECT r; SpanRect(4, j, &r);
        if (r.right < GUT || r.left > cr.right) continue;
        BOOL sel = (selType == 4 && selIdx == j);
        Media *m = &M[T.o[j].m];
        FillRectC(dc, &r, RGB(80, 52, 120));
        RECT st = { r.left, r.top + S(16), r.right, r.bottom };
        DrawStrip(dc, sdc, m, &st, SrcAtO, (void *)(INT_PTR)j);
        SelectClipRgn(dc, clip);
        wchar_t t[200]; wsprintfW(t, TR(L"%.100s  ·  boyut %%%d"), m->name, T.o[j].scale);
        LabelBand(dc, &r, t, sel ? RGB(118, 80, 170) : RGB(62, 40, 96));
        KfMarks(dc, T.o[j].kf, T.o[j].nkf, TX(T.o[j].start), r.top + S(16), &r);
        if (sel) { Frame2(dc, &r, C_WHITE); Handles(dc, &r); }
    }
    // yazı
    for (int j = 0; j < T.nt; j++) {
        RECT r; SpanRect(3, j, &r);
        if (r.right < GUT || r.left > cr.right) continue;
        BOOL sel = (selType == 3 && selIdx == j);
        FillRectC(dc, &r, sel ? RGB(150, 112, 30) : RGB(116, 86, 22));
        RECT trc = r; InflateRect(&trc, -S(8), 0);
        wchar_t t[300]; int k = 0;
        for (wchar_t *p = T.t[j].text; *p && k < 290; p++) t[k++] = (*p == L'\r' || *p == L'\n') ? L' ' : *p;
        t[k] = 0;
        SelectObject(dc, g_fTiny); SetTextColor(dc, C_WHITE);
        DrawTextW(dc, t, -1, &trc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        if (sel) { Frame2(dc, &r, C_WHITE); Handles(dc, &r); }
    }
    // işaretler
    for (int i = 0; i < T.nmk; i++) {
        int x = TX(T.mk[i]);
        POINT tri[3] = { { x - S(5), RULER_H - S(10) }, { x + S(5), RULER_H - S(10) }, { x, RULER_H } };
        HBRUSH gb = CreateSolidBrush(RGB(250, 200, 60)); HPEN gp = CreatePen(PS_SOLID, 1, RGB(250, 200, 60));
        HGDIOBJ o1 = SelectObject(dc, gb), o2 = SelectObject(dc, gp); Polygon(dc, tri, 3);
        MoveToEx(dc, x, RULER_H, NULL); LineTo(dc, x, cr.bottom);
        SelectObject(dc, o1); SelectObject(dc, o2); DeleteObject(gb); DeleteObject(gp);
    }
    int px = TX(playhead);
    RECT ph = { px - 1, 0, px + 1, cr.bottom }; FillRectC(dc, &ph, C_RED);
    POINT tri[3] = { { px - S(7), 0 }, { px + S(7), 0 }, { px, S(10) } };
    HBRUSH rb = CreateSolidBrush(C_RED); HPEN rp = CreatePen(PS_SOLID, 1, C_RED);
    HGDIOBJ o1 = SelectObject(dc, rb), o2 = SelectObject(dc, rp); Polygon(dc, tri, 3); SelectObject(dc, o1); SelectObject(dc, o2); DeleteObject(rb); DeleteObject(rp);
    SelectClipRgn(dc, NULL); DeleteObject(clip);
    if (!T.nv && !T.na && !T.nt && !T.no) {
        RECT er = { GUT, VT_Y, cr.right, VT_Y + VT_H }; SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY);
        DrawTextW(dc, TR(L"Başlamak için \"Video\" düğmesine bas ya da kitaplıkta bir videoya sağ tıklayıp \"Editöre ekle\"yi seç."), -1, &er, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    BitBlt(dc0, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obm); DeleteObject(bm); DeleteDC(dc); DeleteDC(sdc);
    EndPaint(h, &ps);
}
static int HitV(int x, int y, int *edge) {
    if (y < VT_Y || y > VT_Y + VT_H) return -1;
    for (int i = T.nv - 1; i >= 0; i--) { RECT r; ClipRectV(i, &r);
        if (x >= r.left - 1 && x <= r.right + 1) { *edge = (x - r.left < S(8)) ? -1 : (r.right - x < S(8)) ? 1 : 0; return i; } }
    return -1;
}
static int HitSpan(int x, int y, int ty, int *edge) {
    TLGeom();
    int n = SpN(ty);
    for (int j = n - 1; j >= 0; j--) {
        int ry = RowY(ty, *SpTrk(ty, j)); if (y < ry || y > ry + G_rowH[ty]) continue;
        int x0 = TX(SpStart(ty, j)), x1 = TX(SpStart(ty, j) + SpDur(ty, j));
        if (x >= x0 && x <= x1) { *edge = (x - x0 < S(8)) ? -1 : (x1 - x < S(8)) ? 1 : 0; return j; }
    }
    return -1;
}
static double SpMediaMax(int ty, int j) { int m = ty == 2 ? T.a[j].m : T.o[j].m; return M[m].isImage ? 3600 : M[m].dur; }
static void SpSetStart(int ty, int j, double v) { if (ty == 2) T.a[j].start = v; else if (ty == 3) T.t[j].start = v; else T.o[j].start = v; }
static LRESULT CALLBACK TLProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: PaintTL(h); return 0;
    case WM_SETCURSOR: {
        POINT pt; GetCursorPos(&pt); ScreenToClient(h, &pt);
        int e = 0, hit = 0;
        if (HitV(pt.x, pt.y, &e) >= 0 && e) hit = 1;
        for (int ty = 2; ty <= 4 && !hit; ty++) if (HitSpan(pt.x, pt.y, ty, &e) >= 0 && e) hit = 1;
        if (hit || dMode == D_VTRIML || dMode == D_VTRIMR || dMode == D_STRIML || dMode == D_STRIMR) { SetCursor(LoadCursor(NULL, IDC_SIZEWE)); return TRUE; }
        if (dMode == D_VMOVE || dMode == D_SMOVE) { SetCursor(LoadCursor(NULL, IDC_SIZEALL)); return TRUE; }
        break;
    }
    case WM_LBUTTONDBLCLK: { int y = GET_Y_LPARAM(l); if (y < RULER_H) FitZoom(); return 0; }
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: {
        SetFocus(h);
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l), e = 0, i;
        dPushed = FALSE; dStartX = x; dStartY = y; dInsert = -1; dMode = D_NONE; dRowHot = -1;
        if (y < RULER_H || x < GUT) {
            if (m == WM_LBUTTONDOWN) { dMode = D_SCRUB; SeekTo(Snap(XT(x), 0, -1)); }
            else {
                HMENU mm = CreatePopupMenu();
                AppendMenuW(mm, MF_STRING, 1, TR(L"Buraya işaret koy  (M)"));
                AppendMenuW(mm, MF_STRING | (T.nmk ? 0 : MF_GRAYED), 2, TR(L"Tüm işaretleri temizle"));
                AppendMenuW(mm, MF_SEPARATOR, 0, NULL);
                AppendMenuW(mm, MF_STRING, 3, TR(L"Tüm projeyi sığdır  (Z)"));
                POINT pt = { x, y }; ClientToScreen(h, &pt);
                int c = TrackPopupMenu(mm, TPM_RETURNCMD, pt.x, pt.y, 0, g_hwnd, NULL); DestroyMenu(mm);
                if (c == 1) { SeekTo(XT(x)); ToggleMarker(); } else if (c == 2) { PushUndo(); T.nmk = 0; Changed(); } else if (c == 3) FitZoom();
            }
        }
        else if ((i = HitV(x, y, &e)) >= 0) {
            selType = 1; selIdx = i; dIdx = i;
            if (m == WM_LBUTTONDOWN) { dMode = e < 0 ? D_VTRIML : e > 0 ? D_VTRIMR : D_VMOVE; dOrig = T.v[i].in; dOrig2 = T.v[i].out; if (dMode == D_VMOVE) SeekTo(XT(x)); }
        } else {
            int found = 0;
            int order[3] = { 3, 4, 2 };
            for (int q = 0; q < 3 && !found; q++) {
                int ty = order[q];
                if ((i = HitSpan(x, y, ty, &e)) >= 0) {
                    found = 1; selType = ty; selIdx = i; dIdx = i; dType = ty;
                    if (m == WM_LBUTTONDOWN) {
                        dMode = e < 0 ? D_STRIML : e > 0 ? D_STRIMR : D_SMOVE;
                        dOrig = SpStart(ty, i); dOrig2 = SpDur(ty, i);
                        dOrig3 = ty == 2 ? T.a[i].in : ty == 4 ? T.o[i].in : 0;
                    }
                }
            }
            if (!found) { selType = 0; selIdx = -1; if (m == WM_LBUTTONDOWN) { dMode = D_SCRUB; SeekTo(XT(x)); } }
        }
        if (dMode != D_NONE) SetCapture(h);
        UpdateProps();
        InvalidateRect(h, NULL, FALSE);
        if (m == WM_RBUTTONDOWN && selType) {
            HMENU mm = CreatePopupMenu();
            AppendMenuW(mm, MF_STRING, 1, TR(L"Kırmızı çizgide böl\tS"));
            AppendMenuW(mm, MF_STRING, 2, TR(L"Kopyala\tCtrl+C"));
            AppendMenuW(mm, MF_STRING | (CB_type ? 0 : MF_GRAYED), 6, TR(L"Yapıştır\tCtrl+V"));
            AppendMenuW(mm, MF_STRING, 3, TR(L"Çoğalt\tCtrl+D"));
            if (selType == 1) {
                AppendMenuW(mm, MF_SEPARATOR, 0, NULL);
                AppendMenuW(mm, MF_STRING, 4, TR(L"Sesi ayrı parçaya al"));
                AppendMenuW(mm, MF_STRING, 5, TR(L"Kareyi dondur (2 sn)"));
            }
            AppendMenuW(mm, MF_SEPARATOR, 0, NULL);
            AppendMenuW(mm, MF_STRING, 9, TR(L"Sil\tDelete"));
            POINT pt = { x, y }; ClientToScreen(h, &pt);
            int c = TrackPopupMenu(mm, TPM_RETURNCMD, pt.x, pt.y, 0, g_hwnd, NULL);
            DestroyMenu(mm);
            if (c == 1) { SeekTo(XT(x)); Split(); } else if (c == 2) CopySel(); else if (c == 6) Paste(); else if (c == 3) Duplicate();
            else if (c == 4) DetachAudio(); else if (c == 5) { SeekTo(XT(x)); FreezeFrame(); } else if (c == 9) DeleteSel();
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (dMode == D_NONE) return 0;
        int x = GET_X_LPARAM(l);
        double dt = (x - dStartX) / pxps;
        if (dMode == D_SCRUB) { SeekTo(Snap(XT(x), 0, -1)); return 0; }
        if (!dPushed && abs(x - dStartX) > 2 && dMode != D_VMOVE) { PushUndo(); dPushed = TRUE; }
        if (!dPushed && dMode != D_VMOVE && !(dMode == D_SMOVE && abs(GET_Y_LPARAM(l) - dStartY) > S(6))) return 0;
        VClip *vc = (dIdx >= 0 && dIdx < T.nv) ? &T.v[dIdx] : NULL;
        switch (dMode) {
        case D_VTRIML: if (vc) { double f = M[vc->m].isImage ? 1 : vc->speed; double v = dOrig + dt * f; if (v < 0) v = 0; if (v > vc->out - 0.2) v = vc->out - 0.2; vc->in = v; } break;
        case D_VTRIMR: if (vc) { double f = M[vc->m].isImage ? 1 : vc->speed; double v = dOrig2 + dt * f; double mx = M[vc->m].dur; if (v > mx) v = mx; if (v < vc->in + 0.2) v = vc->in + 0.2; vc->out = v; } break;
        case D_VMOVE: {
            if (abs(x - dStartX) < S(6)) { dInsert = -1; return 0; }
            double t = XT(x); int ins = T.nv;
            for (int i = 0; i < T.nv; i++) if (t < VStart(i) + VEff(i) / 2) { ins = i; break; }
            dInsert = ins; break;
        }
        case D_SMOVE: {
            int y = GET_Y_LPARAM(l);
            int r = abs(y - dStartY) > S(6) || dRowHot >= 0 ? RowAt(dType, y) : -2;
            if (r >= 0 && r <= G_rows[dType] && r < MAXTRK) {
                if (!dPushed) { PushUndo(); dPushed = TRUE; }
                dRowHot = r;
                if (r < G_rows[dType]) *SpTrk(dType, dIdx) = r;
            }
            double v = dOrig + dt;
            double s1 = Snap(v, dType, dIdx), s2 = Snap(v + dOrig2, dType, dIdx) - dOrig2;
            v = fabs(s1 - v) <= fabs(s2 - v) ? s1 : s2;
            if (v < 0) v = 0; SpSetStart(dType, dIdx, v); break;
        }
        case D_STRIML: {
            double end = dOrig + dOrig2;
            double ns = Snap(dOrig + dt, dType, dIdx); if (ns > end - 0.2) ns = end - 0.2;
            if (dType == 3) { if (ns < 0) ns = 0; T.t[dIdx].start = ns; T.t[dIdx].dur = end - ns; }
            else {
                double nin = dOrig3 + (ns - dOrig);
                if (nin < 0) { ns -= nin; nin = 0; } if (ns < 0) { nin -= ns; ns = 0; }
                if (dType == 2) { T.a[dIdx].in = nin; T.a[dIdx].start = ns; } else { T.o[dIdx].in = nin; T.o[dIdx].start = ns; }
            }
            break;
        }
        case D_STRIMR: {
            double st = SpStart(dType, dIdx);
            double end = Snap(dOrig + dOrig2 + dt, dType, dIdx); double d = end - st; if (d < 0.2) d = 0.2;
            if (dType == 3) T.t[dIdx].dur = d;
            else {
                double in = dType == 2 ? T.a[dIdx].in : T.o[dIdx].in, mx = SpMediaMax(dType, dIdx);
                if (in + d > mx) d = mx - in;
                if (dType == 2) T.a[dIdx].out = in + d; else T.o[dIdx].out = in + d;
            }
            break;
        }
        }
        E_previewDirty = TRUE;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    case WM_LBUTTONUP:
        if (dMode == D_VMOVE && dInsert >= 0 && dInsert != dIdx && dInsert != dIdx + 1) {
            PushUndo();
            VClip c = T.v[dIdx];
            memmove(&T.v[dIdx], &T.v[dIdx + 1], sizeof(VClip) * (T.nv - dIdx - 1));
            int ins = dInsert > dIdx ? dInsert - 1 : dInsert;
            memmove(&T.v[ins + 1], &T.v[ins], sizeof(VClip) * (T.nv - 1 - ins));
            T.v[ins] = c; selIdx = ins;
            Changed();
        } else if (dPushed) {
            if (dMode == D_SMOVE && dRowHot >= 0 && dRowHot == G_rows[dType] && dRowHot < MAXTRK) *SpTrk(dType, dIdx) = dRowHot;   // yeni iz
            Changed();
        }
        dMode = D_NONE; dInsert = -1; dRowHot = -1; ReleaseCapture();
        UpdateProps();
        if (E_previewDirty && !E_playing) SeekTo(playhead);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(w);
        if (GET_KEYSTATE_WPARAM(w) & MK_CONTROL) {
            POINT pt = { GET_X_LPARAM(l), GET_Y_LPARAM(l) }; ScreenToClient(h, &pt);
            double at = XT(pt.x);
            pxps *= d > 0 ? 1.25 : 0.8; if (pxps < 0.5) pxps = 0.5; if (pxps > 800) pxps = 800;
            scrollT = at - (pt.x - GUT) / pxps; if (scrollT < 0) scrollT = 0;
        } else { scrollT -= (d / 120.0) * (S(80) / pxps); if (scrollT < 0) scrollT = 0; }
        InvalidateRect(h, NULL, FALSE);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------- özellikler paneli (sekmeli, kaydırıcılı) ----------
enum { RK_NUM, RK_CHOICE, RK_TOGGLE, RK_ACTION, RK_TEXT };

typedef struct { int kind, key; const wchar_t *label; double mn, mx; int dec; const wchar_t *unit; const wchar_t **names; int nn; wchar_t icon;
                 int y, h; HWND ctl; RECT slider; } PRow;
#define MAXPR 16
static PRow PR[MAXPR]; static int nPR = 0;
static HWND PT[4]; static int nPT = 0, P_tab[5] = { 0 };
static HWND PE[MAXPR], PB[MAXPR], PE_text;
static int P_scroll = 0, P_contentH = 0, P_drag = -1;
static const wchar_t *TABS_V[4] = { L"Görüntü", L"Efekt", L"Ses", L"Geçiş" };
static const wchar_t *TABS_I[3] = { L"Görüntü", L"Efekt", L"Geçiş" };
static const wchar_t *TABS_T[2] = { L"Metin", L"Stil" };

// seçili klibin anahtar kareleri ve kırmızı çizginin klip içindeki zamanı
static KF *SelKf(int **pn, double *lt) {
    double t = 0, d = 0; KF *kf = NULL;
    if (selType == 1 && selIdx >= 0 && selIdx < T.nv) { kf = T.v[selIdx].kf; *pn = &T.v[selIdx].nkf; t = playhead - VStart(selIdx); d = VEff(selIdx); }
    else if (selType == 4 && selIdx >= 0 && selIdx < T.no) { kf = T.o[selIdx].kf; *pn = &T.o[selIdx].nkf; t = playhead - T.o[selIdx].start; d = T.o[selIdx].out - T.o[selIdx].in; }
    if (!kf) return NULL;
    if (t < 0) t = 0; if (t > d) t = d;
    if (lt) *lt = floor(t * 100 + 0.5) / 100;
    return kf;
}
static double GetBase(int k);
static void SetBase(int k, double v);
static double GetVal(int k) {
    int *n; double lt; KF *kf = KfKey(selType, k) ? SelKf(&n, &lt) : NULL;
    if (kf && KfCount(kf, *n, k)) return KfEval(kf, *n, k, lt, GetBase(k));
    return GetBase(k);
}
static void SetVal(int k, double v) {
    int *n; double lt; KF *kf = KfKey(selType, k) ? SelKf(&n, &lt) : NULL;
    if (kf && KfCount(kf, *n, k)) { KfSet(kf, n, k, lt, v); return; }
    SetBase(k, v);
}
// anahtar kare düğmesi: kırmızı çizgide kare varsa sil, yoksa şimdiki değerle ekle
static void KfToggle(int k) {
    int *n; double lt; KF *kf = SelKf(&n, &lt); if (!kf) return;
    PushUndo();
    int i = KfFind(kf, *n, k, lt);
    if (i >= 0) { double v = kf[i].v; KfDel(kf, n, i); if (!KfCount(kf, *n, k)) SetBase(k, v); }
    else { double v = GetVal(k); KfSet(kf, n, k, lt, v); }
}
static double GetBase(int k) {
    if (selType == 1 && selIdx >= 0 && selIdx < T.nv) { VClip *c = &T.v[selIdx];
        switch (k) {
        case K_VOL: return c->vol * 100; case K_MUTE: return c->mute; case K_DENOISE: return c->denoise; case K_SPEED: return c->speed; case K_REV: return c->rev;
        case K_IMGDUR: return c->out - c->in; case K_ROT: return c->rot; case K_FLIP: return c->flip; case K_FIT: return c->fit; case K_ZOOM: return c->zoom;
        case K_PANX: return c->panx; case K_PANY: return c->pany; case K_KB: return c->kb;
        case K_ZOOM2: return c->zoom2; case K_PANX2: return c->panx2; case K_PANY2: return c->pany2; case K_EASE: return c->ease; case K_FILTER: return c->filter; case K_BRI: return c->bri;
        case K_CON: return c->con; case K_SAT: return c->sat; case K_TEMP: return c->temp; case K_SHARP: return c->sharp; case K_BLUR: return c->blur;
        case K_FX0: case K_FX1: case K_FX2: case K_FX3: return c->fxa[k - K_FX0];
        case K_VIGN: return c->vign; case K_FIN: return c->fin; case K_FOUT: return c->fout; case K_TRANS: return c->trans; case K_TDUR: return c->tdur;
        } }
    if (selType == 2 && selIdx >= 0 && selIdx < T.na) { AClip *c = &T.a[selIdx];
        switch (k) { case K_AVOL: return c->vol * 100; case K_ASTART: return c->start; case K_AFIN: return c->fin; case K_AFOUT: return c->fout; } }
    if (selType == 3 && selIdx >= 0 && selIdx < T.nt) { TClip *c = &T.t[selIdx];
        switch (k) { case K_TSTART: return c->start; case K_TDURT: return c->dur; case K_TANIM: return c->anim; case K_TFONT: return c->font;
                     case K_TSIZE: return c->size; case K_TCOLOR: return c->color; case K_TPOS: return c->pos; case K_TBOX: return c->box; } }
    if (selType == 4 && selIdx >= 0 && selIdx < T.no) { OClip *c = &T.o[selIdx];
        switch (k) { case K_OSTART: return c->start; case K_ODUR: return c->out - c->in; case K_OX: return c->x; case K_OY: return c->y; case K_OSCALE: return c->scale;
                     case K_OOP: return c->op; case K_OKEY: return c->key; case K_OKSIM: return c->ksim; case K_OVOL: return c->vol * 100; case K_OFIN: return c->fin; case K_OFOUT: return c->fout; } }
    return 0;
}
static void SetBase(int k, double v) {
    int iv = (int)floor(v + 0.5);
    if (selType == 1 && selIdx >= 0 && selIdx < T.nv) { VClip *c = &T.v[selIdx];
        switch (k) {
        case K_VOL: c->vol = v / 100; break; case K_MUTE: c->mute = iv; break; case K_DENOISE: c->denoise = iv; break; case K_SPEED: c->speed = v; break;
        case K_REV: c->rev = iv; break; case K_IMGDUR: c->out = c->in + v; break; case K_ROT: c->rot = iv; break; case K_FLIP: c->flip = iv; break;
        case K_FIT: c->fit = iv; break; case K_ZOOM: c->zoom = iv; break; case K_PANX: c->panx = iv; break; case K_PANY: c->pany = iv; break;
        case K_KB: c->kb = iv; break; case K_ZOOM2: c->zoom2 = iv; break; case K_PANX2: c->panx2 = iv; break; case K_PANY2: c->pany2 = iv; break; case K_EASE: c->ease = iv; break; case K_FILTER: c->filter = iv; break; case K_BRI: c->bri = iv; break; case K_CON: c->con = iv; break;
        case K_SAT: c->sat = iv; break; case K_TEMP: c->temp = iv; break; case K_SHARP: c->sharp = iv; break; case K_BLUR: c->blur = iv; break;
        case K_FX0: case K_FX1: case K_FX2: case K_FX3: c->fxa[k - K_FX0] = iv; break;
        case K_VIGN: c->vign = iv; break; case K_FIN: c->fin = iv; break; case K_FOUT: c->fout = iv; break; case K_TRANS: c->trans = iv; break; case K_TDUR: c->tdur = v; break;
        } return; }
    if (selType == 2 && selIdx >= 0 && selIdx < T.na) { AClip *c = &T.a[selIdx];
        switch (k) { case K_AVOL: c->vol = v / 100; break; case K_ASTART: c->start = v; break; case K_AFIN: c->fin = iv; break; case K_AFOUT: c->fout = iv; break; } return; }
    if (selType == 3 && selIdx >= 0 && selIdx < T.nt) { TClip *c = &T.t[selIdx];
        switch (k) { case K_TSTART: c->start = v; break; case K_TDURT: c->dur = v; break; case K_TANIM: c->anim = iv; break; case K_TFONT: c->font = iv; break;
                     case K_TSIZE: c->size = iv; break; case K_TCOLOR: c->color = iv; break; case K_TPOS: c->pos = iv; break; case K_TBOX: c->box = iv; break; } return; }
    if (selType == 4 && selIdx >= 0 && selIdx < T.no) { OClip *c = &T.o[selIdx];
        switch (k) { case K_OSTART: c->start = v; break; case K_ODUR: c->out = c->in + v; break; case K_OX: c->x = iv; break; case K_OY: c->y = iv; break;
                     case K_OSCALE: c->scale = iv; break; case K_OOP: c->op = iv; break; case K_OKEY: c->key = iv; break; case K_OKSIM: c->ksim = iv; break; case K_OVOL: c->vol = v / 100; break; case K_OFIN: c->fin = iv; break; case K_OFOUT: c->fout = iv; break; } }
}
static void RowNum(int key, const wchar_t *label, double mn, double mx, int dec, const wchar_t *unit) {
    if (nPR >= MAXPR) return; PRow *r = &PR[nPR++]; memset(r, 0, sizeof(*r));
    r->kind = RK_NUM; r->key = key; r->label = label; r->mn = mn; r->mx = mx; r->dec = dec; r->unit = unit;
}
static void RowChoice(int key, const wchar_t *label, const wchar_t **names, int nn) {
    if (nPR >= MAXPR) return; PRow *r = &PR[nPR++]; memset(r, 0, sizeof(*r));
    r->kind = RK_CHOICE; r->key = key; r->label = label; r->names = names; r->nn = nn;
}
static void RowToggle(int key, const wchar_t *label) { if (nPR >= MAXPR) return; PRow *r = &PR[nPR++]; memset(r, 0, sizeof(*r)); r->kind = RK_TOGGLE; r->key = key; r->label = label; }
static void RowAction(int key, wchar_t icon, const wchar_t *label) { if (nPR >= MAXPR) return; PRow *r = &PR[nPR++]; memset(r, 0, sizeof(*r)); r->kind = RK_ACTION; r->key = key; r->label = label; r->icon = icon; }
static void RowText(void) { if (nPR >= MAXPR) return; PRow *r = &PR[nPR++]; memset(r, 0, sizeof(*r)); r->kind = RK_TEXT; r->key = K_TEXT; }

static int CurTabCount(const wchar_t ***names) {
    if (selType == 1 && selIdx >= 0 && selIdx < T.nv) { if (M[T.v[selIdx].m].isImage) { *names = TABS_I; return 3; } *names = TABS_V; return 4; }
    if (selType == 3 && selIdx >= 0 && selIdx < T.nt) { *names = TABS_T; return 2; }
    *names = NULL; return 0;
}
static void BuildRows(void) {
    nPR = 0;
    int tab = (selType >= 1 && selType <= 4) ? P_tab[selType] : 0;
    if (selType == 1 && selIdx >= 0 && selIdx < T.nv) {
        VClip *c = &T.v[selIdx]; BOOL img = M[c->m].isImage;
        const wchar_t **tn; int nt = CurTabCount(&tn); if (tab >= nt) tab = 0;
        const wchar_t *name = tn[tab];
        if (!lstrcmpW(name, L"Görüntü")) {
            if (img) RowNum(K_IMGDUR, TR(L"Süre"), 0.5, 600, 1, TR(L"sn"));
            else { RowNum(K_SPEED, TR(L"Hız"), 0.25, 4, 2, L"x"); RowToggle(K_REV, TR(L"Ters oynat")); }
            RowChoice(K_ROT, TR(L"Döndür"), ROTNAME, 4);
            RowToggle(K_FLIP, TR(L"Aynala"));
            RowChoice(K_FIT, TR(L"Çerçeveye"), FITNAME, 3);
            RowChoice(K_KB, TR(L"Hareket"), KBNAME, 4);
            BOOL kf = c->kb == 3;
            RowNum(K_ZOOM, kf ? TR(L"Başta yakınlaştır") : TR(L"Yakınlaştır"), 100, 300, 0, L"%");
            if (c->zoom > 100) { RowNum(K_PANX, kf ? TR(L"Başta yatay") : TR(L"Yatay kaydır"), -100, 100, 0, NULL); RowNum(K_PANY, kf ? TR(L"Başta dikey") : TR(L"Dikey kaydır"), -100, 100, 0, NULL); }
            if (kf) {
                RowNum(K_ZOOM2, TR(L"Sonda yakınlaştır"), 100, 300, 0, L"%");
                if (c->zoom2 > 100) { RowNum(K_PANX2, TR(L"Sonda yatay"), -100, 100, 0, NULL); RowNum(K_PANY2, TR(L"Sonda dikey"), -100, 100, 0, NULL); }
                RowToggle(K_EASE, TR(L"Yumuşak hızlan / yavaşla"));
            }
        } else if (!lstrcmpW(name, L"Efekt")) {
            RowAction(K_FXADD, 0xE710, TR(L"Efekt ekle / kaldır…"));
            for (int q = 0; q < 4; q++) if (c->fx[q] > 0 && c->fx[q] < NFX) RowNum(K_FX0 + q, TR(FX[c->fx[q]].name), 0, 100, 0, L"%");
            RowChoice(K_FILTER, TR(L"Filtre"), FILTNAME, NFILT);
            RowNum(K_BRI, TR(L"Parlaklık"), -100, 100, 0, NULL); RowNum(K_CON, TR(L"Kontrast"), -100, 100, 0, NULL);
            RowNum(K_SAT, TR(L"Doygunluk"), -100, 100, 0, NULL); RowNum(K_TEMP, TR(L"Sıcaklık"), -100, 100, 0, NULL);
            RowNum(K_SHARP, TR(L"Keskinlik"), 0, 100, 0, NULL); RowNum(K_BLUR, TR(L"Bulanıklık"), 0, 100, 0, NULL); RowNum(K_VIGN, TR(L"Vinyet"), 0, 100, 0, NULL);
            RowAction(K_RESETCOL, 0xE72C, TR(L"Renk ayarlarını sıfırla"));
        } else if (!lstrcmpW(name, L"Ses")) {
            RowNum(K_VOL, TR(L"Ses"), 0, 300, 0, L"%"); RowToggle(K_MUTE, TR(L"Sessiz")); RowToggle(K_DENOISE, TR(L"Sesi iyileştir (gürültü azalt)"));
            RowAction(K_DETACH, 0xE8D6, TR(L"Sesi ayrı parçaya al"));
        } else {
            RowToggle(K_FIN, TR(L"Yavaş belir")); RowToggle(K_FOUT, TR(L"Yavaş kaybol"));
            if (selIdx < T.nv - 1) { RowChoice(K_TRANS, TR(L"Sonrakine geçiş"), TRNAME, NTRANS); if (c->trans) RowNum(K_TDUR, TR(L"Geçiş süresi"), 0.2, 3, 1, TR(L"sn")); }
            if (!img) RowAction(K_FREEZE, 0xE722, TR(L"Kırmızı çizgideki kareyi dondur"));
        }
    } else if (selType == 2 && selIdx >= 0 && selIdx < T.na) {
        RowNum(K_AVOL, TR(L"Ses"), 0, 300, 0, L"%"); RowNum(K_ASTART, TR(L"Başlangıç"), 0, 36000, 1, TR(L"sn"));
        RowToggle(K_AFIN, TR(L"Yavaş açılış")); RowToggle(K_AFOUT, TR(L"Yavaş kapanış"));
    } else if (selType == 3 && selIdx >= 0 && selIdx < T.nt) {
        if (tab == 0) { RowText(); RowNum(K_TSTART, TR(L"Başlangıç"), 0, 36000, 1, TR(L"sn")); RowNum(K_TDURT, TR(L"Süre"), 0.2, 3600, 1, TR(L"sn")); RowChoice(K_TANIM, TR(L"Animasyon"), ANIMNAME, 3); }
        else { RowChoice(K_TFONT, TR(L"Yazı tipi"), FONTNAME, NFONT); RowNum(K_TSIZE, TR(L"Boyut"), 2, 40, 0, NULL); RowChoice(K_TCOLOR, TR(L"Renk"), COLNAME, 6);
               RowChoice(K_TPOS, TR(L"Konum"), POS9, 9); RowToggle(K_TBOX, TR(L"Arka plan kutusu")); }
    } else if (selType == 4 && selIdx >= 0 && selIdx < T.no) {
        OClip *o = &T.o[selIdx]; Media *m = &M[o->m];
        RowNum(K_OSTART, TR(L"Başlangıç"), 0, 36000, 1, TR(L"sn"));
        if (m->isImage) RowNum(K_ODUR, TR(L"Süre"), 0.5, 3600, 1, TR(L"sn"));
        RowNum(K_OX, TR(L"Yatay konum"), 0, 100, 0, L"%"); RowNum(K_OY, TR(L"Dikey konum"), 0, 100, 0, L"%");
        RowNum(K_OSCALE, TR(L"Boyut"), 5, 100, 0, L"%"); RowNum(K_OOP, TR(L"Opaklık"), 0, 100, 0, L"%");
        RowChoice(K_OKEY, TR(L"Arka planı kaldır"), KEYNAME, 3);
        if (o->key) RowNum(K_OKSIM, TR(L"Hassasiyet"), 1, 80, 0, NULL);
        if (m->hasAudio && !m->isImage) RowNum(K_OVOL, TR(L"Ses"), 0, 300, 0, L"%");
        RowToggle(K_OFIN, TR(L"Yavaş belir")); RowToggle(K_OFOUT, TR(L"Yavaş kaybol"));
    }
}
static void SetEditNum(HWND e, double v, int dec) {
    char b[32]; snprintf(b, sizeof(b), dec == 2 ? "%.2f" : dec ? "%.1f" : "%.0f", v);
    wchar_t w[32]; MultiByteToWideChar(CP_UTF8, 0, b, -1, w, 32);
    if (GetFocus() != e) { wchar_t cur[32]; GetWindowTextW(e, cur, 32); if (lstrcmpW(cur, w)) SetWindowTextW(e, w); }
}
static double EditNum(HWND e) { wchar_t t[32]; GetWindowTextW(e, t, 32); for (wchar_t *c = t; *c; c++) if (*c == L',') *c = L'.'; return wcstod(t, NULL); }
#define PHEAD S(70)
static int RowsTop(void) { return PHEAD + (nPT ? S(40) : 0); }
static void LayoutProps(void) {
    if (!E_props) return;
    RECT cr; GetClientRect(E_props, &cr);
    int x0 = S(14), W = cr.right - S(28);
    // sekmeler
    const wchar_t **tn; int nt = CurTabCount(&tn); nPT = nt;
    int tx = x0 - S(4);
    for (int i = 0; i < 4; i++) {
        if (i < nt) { SetWindowTextW(PT[i], TR(tn[i])); BtnOn(PT[i], i == P_tab[selType]); int bw = BtnFitWidth(PT[i]) - S(4); MoveWindow(PT[i], tx, PHEAD, bw, S(34), TRUE); tx += bw; ShowWindow(PT[i], SW_SHOW); InvalidateRect(PT[i], NULL, FALSE); }
        else ShowWindow(PT[i], SW_HIDE);
    }
    int y = RowsTop() + S(8) - P_scroll;
    for (int i = 0; i < MAXPR; i++) { ShowWindow(PE[i], SW_HIDE); ShowWindow(PB[i], SW_HIDE); }
    ShowWindow(PE_text, SW_HIDE);
    int top = RowsTop();
    for (int i = 0; i < nPR; i++) {
        PRow *r = &PR[i]; r->y = y; r->ctl = NULL;
        BOOL vis = (y >= top - 2) && (y + S(34) <= cr.bottom);
        switch (r->kind) {
        case RK_NUM: {
            r->h = S(36);
            int ew = S(58);
            r->ctl = PE[i];
            if (vis) { MoveWindow(PE[i], x0 + W - ew + S(6), y + S(9), ew - S(12), S(18), TRUE); ShowWindow(PE[i], SW_SHOW); }
            SetEditNum(PE[i], GetVal(r->key), r->dec);
            SetRect(&r->slider, x0 + S(104), y, x0 + W - ew - S(12), y + r->h);
            break;
        }
        case RK_CHOICE: case RK_TOGGLE: case RK_ACTION: {
            r->h = S(40);
            wchar_t t[400];
            if (r->kind == RK_CHOICE) { int v = (int)GetVal(r->key); if (v < 0 || v >= r->nn) v = 0; wsprintfW(t, L"%s:  %s  ▾", r->label, TR(r->names[v])); BtnStyle(PB[i], BST_DROP, TRUE); BtnOn(PB[i], TRUE); }
            else if (r->kind == RK_TOGGLE) { wsprintfW(t, L"%s: %s", r->label, GetVal(r->key) ? TR(L"AÇIK") : TR(L"KAPALI")); BtnStyle(PB[i], BST_GRAY, TRUE); }
            else { wsprintfW(t, L"%c  %s", r->icon, r->label); BtnStyle(PB[i], BST_GRAY, TRUE); }
            SetWindowTextW(PB[i], t); r->ctl = PB[i];
            if (vis) { MoveWindow(PB[i], x0, y + S(3), W, S(34), TRUE); ShowWindow(PB[i], SW_SHOW); InvalidateRect(PB[i], NULL, FALSE); }
            break;
        }
        case RK_TEXT: {
            r->h = S(84); r->ctl = PE_text;
            if (vis) { MoveWindow(PE_text, x0 + S(8), y + S(8), W - S(16), S(66), TRUE); ShowWindow(PE_text, SW_SHOW); }
            if (GetFocus() != PE_text && selType == 3 && selIdx >= 0) { wchar_t cur[256]; GetWindowTextW(PE_text, cur, 256); if (lstrcmpW(cur, T.t[selIdx].text)) SetWindowTextW(PE_text, T.t[selIdx].text); }
            break;
        }
        }
        y += r->h + S(2);
    }
    P_contentH = y + P_scroll - top;
    InvalidateRect(E_props, NULL, FALSE);
}
static void UpdateProps(void) {
    if (!E_props) return;
    static int lastType = -1, lastIdx = -1;
    if (lastType != selType || lastIdx != selIdx) { P_scroll = 0; lastType = selType; lastIdx = selIdx; }
    BuildRows();
    LayoutProps();
}
static void PropChanged(BOOL rebuild) {
    Changed();
    if (rebuild) UpdateProps(); else LayoutProps();
    if (selType == 3) UpdateOverlay();
    if (!E_playing) SeekTo(playhead);
}
static void ApplyEdit(HWND e) {
    for (int i = 0; i < nPR; i++) {
        PRow *r = &PR[i];
        if (r->ctl != e) continue;
        if (r->kind == RK_TEXT) {
            if (selType != 3 || selIdx < 0) return;
            wchar_t t[256]; GetWindowTextW(PE_text, t, 256);
            if (!lstrcmpW(t, T.t[selIdx].text)) return;
            PushUndo(); lstrcpyW(T.t[selIdx].text, t); PropChanged(FALSE); return;
        }
        double v = EditNum(e); if (v < r->mn) v = r->mn; if (v > r->mx) v = r->mx;
        if (fabs(v - GetVal(r->key)) < 1e-6) { SetEditNum(e, v, r->dec); return; }
        PushUndo(); SetVal(r->key, v);
        PropChanged(r->key == K_ZOOM || r->key == K_ZOOM2 || r->key == K_TRANS);
        return;
    }
}
// efekt tarayıcısı: kategorilere ayrılmış efekt listesi (açıklamalarıyla), altta eklenmiş efektleri kaldırma
static void FxBrowser(void) {
    if (selType != 1 || selIdx < 0 || selIdx >= T.nv) return;
    VClip *c = &T.v[selIdx];
    HMENU m = CreatePopupMenu();
    const wchar_t *cats[3] = { L"Renk", L"Netlik", L"Stil" };
    int nused = 0; for (int q = 0; q < 4; q++) if (c->fx[q]) nused++;
    for (int k = 0; k < 3; k++) {
        HMENU sub = CreatePopupMenu();
        for (int f = 1; f < NFX; f++) if (!lstrcmpW(FX[f].cat, cats[k])) {
            BOOL has = FALSE; for (int q = 0; q < 4; q++) if (c->fx[q] == f) has = TRUE;
            wchar_t t[600]; _snwprintf(t, 599, L"%ls\t%ls", TR(FX[f].name), TR(FX[f].desc)); t[599] = 0;
            AppendMenuW(sub, MF_STRING | (has || nused >= 4 ? MF_GRAYED : 0), 100 + f, t);
        }
        AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, TR(cats[k]));
    }
    if (nused) {
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        for (int q = 0; q < 4; q++) if (c->fx[q] > 0 && c->fx[q] < NFX) { wchar_t t[200]; wsprintfW(t, TR(L"Kaldır: %s"), TR(FX[c->fx[q]].name)); AppendMenuW(m, MF_STRING, 200 + q, t); }
    }
    if (nused >= 4) { AppendMenuW(m, MF_SEPARATOR, 0, NULL); AppendMenuW(m, MF_STRING | MF_GRAYED, 1, TR(L"Bir klipte en fazla 4 efekt olabilir")); }
    POINT pt; GetCursorPos(&pt);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD, pt.x, pt.y, 0, g_hwnd, NULL); DestroyMenu(m);
    if (cmd >= 101 && cmd < 100 + NFX) {
        for (int q = 0; q < 4; q++) if (!c->fx[q]) { PushUndo(); c = &T.v[selIdx]; c->fx[q] = cmd - 100; c->fxa[q] = FX[cmd - 100].def; PropChanged(TRUE);
            wchar_t t[512]; wsprintfW(t, TR(L"%s eklendi. Yoğunluğunu kaydırıcıyla ayarla; ◆ ile zaman içinde değiştirebilirsin."), TR(FX[cmd - 100].name)); SetStatusText(t); break; }
    } else if (cmd >= 200 && cmd < 204) {
        PushUndo(); c = &T.v[selIdx]; int q = cmd - 200;
        for (int i = c->nkf - 1; i >= 0; i--) if (c->kf[i].key == K_FX0 + q) KfDel(c->kf, &c->nkf, i);
        c->fx[q] = 0; c->fxa[q] = 0; PropChanged(TRUE);
    }
}
static void DoAction(int key) {
    if (key == K_FXADD) { FxBrowser(); return; }
    if (key == K_DETACH) DetachAudio();
    else if (key == K_FREEZE) FreezeFrame();
    else if (key == K_RESETCOL && selType == 1 && selIdx >= 0) {
        PushUndo(); VClip *c = &T.v[selIdx]; c->filter = c->bri = c->con = c->sat = c->temp = c->sharp = c->blur = c->vign = 0; PropChanged(FALSE);
    }
}
static void RowClick(int i) {
    PRow *r = &PR[i];
    if (r->kind == RK_TOGGLE) { PushUndo(); SetVal(r->key, GetVal(r->key) ? 0 : 1); PropChanged(FALSE); }
    else if (r->kind == RK_ACTION) DoAction(r->key);
    else if (r->kind == RK_CHOICE) {
        HMENU m = CreatePopupMenu(); int cur = (int)GetVal(r->key);
        for (int k = 0; k < r->nn; k++) AppendMenuW(m, MF_STRING | (k == cur ? MF_CHECKED : 0), k + 1, TR(r->names[k]));
        RECT br; GetWindowRect(r->ctl, &br);
        int c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL);
        DestroyMenu(m);
        if (c > 0 && c - 1 != cur) { PushUndo(); SetVal(r->key, c - 1); PropChanged(r->key == K_TRANS || r->key == K_KB || r->key == K_OKEY); }
    }
}
static void SliderSet(int i, int x) {
    PRow *r = &PR[i];
    double f = (double)(x - r->slider.left) / (r->slider.right - r->slider.left);
    if (f < 0) f = 0; if (f > 1) f = 1;
    double v = r->mn + f * (r->mx - r->mn);
    if (r->dec == 0) v = floor(v + 0.5); else if (r->dec == 1) v = floor(v * 10 + 0.5) / 10; else v = floor(v * 20 + 0.5) / 20;
    // sık kullanılan değerlere yapış (0, 100, 1x)
    double snapv[3] = { 0, 100, 1 }; double tol = (r->mx - r->mn) * 0.02;
    for (int q = 0; q < 3; q++) if (snapv[q] >= r->mn && snapv[q] <= r->mx && fabs(v - snapv[q]) < tol) v = snapv[q];
    SetVal(r->key, v);
    SetEditNum(r->ctl, v, r->dec);
    E_previewDirty = TRUE;
    InvalidateRect(E_props, NULL, FALSE); InvalidateRect(E_tl, NULL, FALSE);
    if (selType == 3 || selType == 4) { UpdateOverlay(); if (selType == 4) { E_curOv = -2; SyncOvl(TRUE); } }
}
static double SliderRange(PRow *r) { return r->mx > 1000 ? 0 : 1; }
static void PaintProps(HWND h) {
    PAINTSTRUCT ps; HDC dc0 = BeginPaint(h, &ps);
    RECT cr; GetClientRect(h, &cr);
    HDC dc = CreateCompatibleDC(dc0); HBITMAP bm = CreateCompatibleBitmap(dc0, cr.right, cr.bottom); HGDIOBJ obm = SelectObject(dc, bm);
    FillRectC(dc, &cr, C_PANEL);
    SetBkMode(dc, TRANSPARENT);
    int x0 = S(14), W = cr.right - S(28);
    BOOL v = (selType == 1 && selIdx >= 0 && selIdx < T.nv), au = (selType == 2 && selIdx >= 0 && selIdx < T.na),
         tx = (selType == 3 && selIdx >= 0 && selIdx < T.nt), ov = (selType == 4 && selIdx >= 0 && selIdx < T.no);
    RECT r = { x0, S(12), x0 + W, S(30) };
    SelectObject(dc, g_fTiny); SetTextColor(dc, C_GRAY);
    const wchar_t *kind = v ? (M[T.v[selIdx].m].isImage ? TR(L"FOTOĞRAF KLİBİ") : TR(L"VİDEO KLİBİ")) : au ? TR(L"MÜZİK") : tx ? TR(L"YAZI") : ov ? TR(L"KATMAN") : TR(L"ÖZELLİKLER");
    DrawTextW(dc, kind, -1, &r, DT_LEFT | DT_SINGLELINE);
    if (!v && !au && !tx && !ov) {
        RECT q = { x0, S(40), x0 + W, cr.bottom - S(10) };
        SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY);
        DrawTextW(dc, TR(L"Zaman çizelgesinde bir klibe tıkla; ayarları burada görünür.\n\n"
                      L"Kenarı sürükle: kırp  ·  Klibi sürükle: taşı\n"
                      L"S: böl  ·  Delete: sil  ·  Ctrl+C / V / D\n"
                      L"Boşluk veya K / L: duraklat / oynat\n"
                      L"J: 1 sn geri  ·  , ve . : kare kare\n"
                      L"M: işaret  ·  Z: tümünü sığdır\n"
                      L"Ctrl + tekerlek: yakınlaştır\n"
                      L"Ctrl+Z / Ctrl+Y: geri al / yinele\n"
                      L"Ctrl+S: projeyi kaydet"), -1, &q, DT_LEFT | DT_WORDBREAK);
    } else {
        const wchar_t *nm = v ? M[T.v[selIdx].m].name : au ? M[T.a[selIdx].m].name : ov ? M[T.o[selIdx].m].name : TR(L"Yazı");
        RECT rn = { x0, S(28), x0 + W, S(48) };
        SelectObject(dc, g_fSemi); SetTextColor(dc, C_WHITE);
        DrawTextW(dc, nm, -1, &rn, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        wchar_t info[400] = L"";
        if (v) { VClip *c = &T.v[selIdx]; wchar_t i1[32], o1[32], d1[32]; FmtTC(c->in, i1); FmtTC(c->out, o1); FmtTC(VEff(selIdx), d1);
            if (M[c->m].isImage) wsprintfW(info, TR(L"Ekranda %s"), d1); else wsprintfW(info, TR(L"Kaynaktan %s – %s  ·  %s"), i1, o1, d1); }
        else if (au || ov) { int ty = au ? 2 : 4; wchar_t i1[32], d1[32]; FmtTC(SpStart(ty, selIdx), i1); FmtTC(SpDur(ty, selIdx), d1); wsprintfW(info, TR(L"%s anında başlar  ·  %s"), i1, d1); }
        else if (tx) { wchar_t s1[32], e1[32]; FmtTC(T.t[selIdx].start, s1); FmtTC(T.t[selIdx].start + T.t[selIdx].dur, e1); wsprintfW(info, TR(L"Ekranda %s – %s"), s1, e1); }
        RECT ri = { x0, S(48), x0 + W, S(66) };
        SelectObject(dc, g_fTiny); SetTextColor(dc, C_GRAY);
        DrawTextW(dc, info, -1, &ri, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (nPT) { RECT ln = { x0, PHEAD + S(34), x0 + W, PHEAD + S(35) }; FillRectC(dc, &ln, C_SEP); }
        int top = RowsTop();
        HRGN rg = CreateRectRgn(0, top, cr.right, cr.bottom); SelectClipRgn(dc, rg);
        for (int i = 0; i < nPR; i++) {
            PRow *pr = &PR[i];
            if (pr->y + pr->h < top || pr->y > cr.bottom) continue;
            if (pr->kind == RK_NUM) {
                BOOL kk = KfKey(selType, pr->key);
                RECT lr = { x0, pr->y, pr->slider.left - (kk ? S(24) : S(6)), pr->y + pr->h };
                if (kk) {   // anahtar kare düğmesi (elmas)
                    int *kn; double lt; KF *kf = SelKf(&kn, &lt);
                    int cnt = kf ? KfCount(kf, *kn, pr->key) : 0; BOOL here = kf && KfFind(kf, *kn, pr->key, lt) >= 0;
                    int cx = pr->slider.left - S(14), cy = pr->y + pr->h / 2, rr = S(6);
                    POINT d[4] = { { cx, cy - rr }, { cx + rr, cy }, { cx, cy + rr }, { cx - rr, cy } };
                    COLORREF col = cnt ? RGB(250, 200, 60) : RGB(110, 110, 110);
                    HPEN pn = CreatePen(PS_SOLID, S(2) > 1 ? 2 : 1, col); HBRUSH br = here ? CreateSolidBrush(col) : (HBRUSH)GetStockObject(NULL_BRUSH);
                    HGDIOBJ o1 = SelectObject(dc, pn), o2 = SelectObject(dc, br); Polygon(dc, d, 4); SelectObject(dc, o1); SelectObject(dc, o2);
                    DeleteObject(pn); if (here) DeleteObject(br);
                }
                SelectObject(dc, g_fSmall); SetTextColor(dc, C_WHITE);
                DrawTextW(dc, pr->label, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                if (SliderRange(pr) > 0) {
                    int cy = pr->y + pr->h / 2;
                    RECT trk = { pr->slider.left, cy - S(2), pr->slider.right, cy + S(2) }; FillRound(dc, &trk, RGB(78, 78, 78), S(4));
                    double val = GetVal(pr->key), f = (val - pr->mn) / (pr->mx - pr->mn); if (f < 0) f = 0; if (f > 1) f = 1;
                    double z = pr->mn < 0 ? (0 - pr->mn) / (pr->mx - pr->mn) : 0;
                    int xz = pr->slider.left + (int)((pr->slider.right - pr->slider.left) * z), xv = pr->slider.left + (int)((pr->slider.right - pr->slider.left) * f);
                    RECT fl = { xz < xv ? xz : xv, cy - S(2), xz < xv ? xv : xz, cy + S(2) }; if (fl.right - fl.left > 1) FillRectC(dc, &fl, C_GREEN);
                    RECT kn = { xv - S(7), cy - S(7), xv + S(7), cy + S(7) }; FillRound(dc, &kn, i == P_drag ? RGB(255, 255, 255) : RGB(225, 225, 225), S(14));
                }
                RECT eb; GetWindowRect(PE[i], &eb); MapWindowPoints(NULL, h, (POINT *)&eb, 2);
                if (IsWindowVisible(PE[i])) { InflateRect(&eb, S(6), S(8)); FillRound(dc, &eb, C_EDIT, S(5)); }
                if (pr->unit) { RECT ur = { eb.right - S(2), pr->y, eb.right + S(14), pr->y + pr->h }; SelectObject(dc, g_fTiny); SetTextColor(dc, C_GRAY); DrawTextW(dc, pr->unit, -1, &ur, DT_LEFT | DT_VCENTER | DT_SINGLELINE); }
            } else if (pr->kind == RK_TEXT) {
                RECT tb = { x0, pr->y + S(2), x0 + W, pr->y + pr->h - S(2) }; FillRound(dc, &tb, C_EDIT, S(6));
            }
        }
        SelectClipRgn(dc, NULL); DeleteObject(rg);
        if (P_contentH > cr.bottom - top) {   // kaydırma göstergesi
            int vh = cr.bottom - top, th = vh * vh / P_contentH; if (th < S(20)) th = S(20);
            int ty = top + (vh - th) * P_scroll / (P_contentH - vh > 0 ? P_contentH - vh : 1);
            RECT sb = { cr.right - S(5), ty, cr.right - S(2), ty + th }; FillRound(dc, &sb, RGB(90, 90, 90), S(3));
        }
    }
    BitBlt(dc0, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obm); DeleteObject(bm); DeleteDC(dc);
    EndPaint(h, &ps);
}
static int KfHit(int x, int y) {
    for (int i = 0; i < nPR; i++) if (PR[i].kind == RK_NUM && KfKey(selType, PR[i].key) && y >= PR[i].y && y < PR[i].y + PR[i].h && abs(x - (PR[i].slider.left - S(14))) <= S(9)) return i;
    return -1;
}
static void KfPanelRefresh(void) {   // kırmızı çizgi oynayınca animasyonlu ayarların değerini göster
    if (!E_props || E_playing || P_drag >= 0) return;
    int *n; KF *kf = SelKf(&n, NULL);
    if (kf && *n) LayoutProps();
}
static int SliderHit(int x, int y) {
    for (int i = 0; i < nPR; i++) if (PR[i].kind == RK_NUM && SliderRange(&PR[i]) > 0 && y >= PR[i].y && y < PR[i].y + PR[i].h && x >= PR[i].slider.left - S(8) && x <= PR[i].slider.right + S(8)) return i;
    return -1;
}
static LRESULT CALLBACK PropsProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: PaintProps(h); return 0;
    case WM_DRAWITEM: DrawButton((DRAWITEMSTRUCT *)l); return TRUE;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_EDIT); return (LRESULT)g_brEdit;
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (id >= ID_PT0 && id < ID_PT0 + 4) { if (selType >= 1 && selType <= 4) P_tab[selType] = id - ID_PT0; P_scroll = 0; UpdateProps(); return 0; }
        if (id >= ID_PB0 && id < ID_PB0 + MAXPR) { int i = id - ID_PB0; if (i < nPR) RowClick(i); SetFocus(E_tl); return 0; }
        if ((id >= ID_PE0 && id < ID_PE0 + MAXPR) || id == ID_PTEXT) { if (code == EN_KILLFOCUS) ApplyEdit((HWND)l); return 0; }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l), i;
        if ((i = KfHit(x, y)) >= 0) { SetFocus(E_tl); KfToggle(PR[i].key); PropChanged(FALSE); InvalidateRect(E_tl, NULL, FALSE); return 0; }
        i = SliderHit(x, y);
        if (i >= 0) { SetFocus(E_tl); PushUndo(); P_drag = i; SetCapture(h); SliderSet(i, x); }
        return 0;
    }
    case WM_MOUSEMOVE: if (P_drag >= 0) SliderSet(P_drag, GET_X_LPARAM(l)); return 0;
    case WM_LBUTTONUP:
        if (P_drag >= 0) { int k = PR[P_drag].key; P_drag = -1; ReleaseCapture(); PropChanged(k == K_ZOOM || k == K_ZOOM2); }
        return 0;
    case WM_SETCURSOR: {
        POINT pt; GetCursorPos(&pt); ScreenToClient(h, &pt);
        if (KfHit(pt.x, pt.y) >= 0) {
            SetCursor(LoadCursor(NULL, IDC_HAND));
            SetStatusText(TR(L"Anahtar kare: kırmızı çizginin olduğu anda bu ayarın değerini kaydeder. Başka bir anda değeri değiştirince ayar iki kare arasında yavaşça değişir. Tekrar tıklayınca kare silinir."));
            return TRUE;
        }
        if (SliderHit(pt.x, pt.y) >= 0) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
        break;
    }
    case WM_MOUSEWHEEL: {
        RECT cr; GetClientRect(h, &cr);
        int vh = cr.bottom - RowsTop(), mx = P_contentH - vh; if (mx < 0) mx = 0;
        P_scroll -= GET_WHEEL_DELTA_WPARAM(w) / 120 * S(40);
        if (P_scroll < 0) P_scroll = 0; if (P_scroll > mx) P_scroll = mx;
        LayoutProps();
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------- dışa aktarma ----------
typedef struct { int W, H, fps, audioOnly, crf, codec; } ExpCfg;   // codec: 0 H.264, 1 H.265, 2 GIF, 3 AV1
static void Esc(const wchar_t *path, char *out, int cap) {   // drawtext için yol: C\:/a/b.txt
    char *u = ToUtf8(path); int k = 0;
    for (char *p = u; *p && k < cap - 3; p++) {
        if (*p == '\\') out[k++] = '/';
        else if (*p == ':') { out[k++] = '\\'; out[k++] = ':'; }
        else if (*p == '\'') { out[k++] = '_'; }
        else out[k++] = *p;
    }
    out[k] = 0; free(u);
}
// Dışa aktarmada hangi ekran kartı kodlayıcısı çalışıyor? (bir kez denenir, ayarlara yazılır)
// Ölçüm (12.12, RTX 4050 + Iris Xe): işlemciyle (x264 medium) 1080p dışa aktarma birkaç kat yavaş; NVENC/QSV gerçek zamanın çok üstünde.
static int E_hwFail = 0;   // bu oturumda ekran kartıyla dışa aktarma başarısız olduysa: kalıcı kapatmak yerine yalnızca bu oturumda işlemci
static int HwEnc(void) {
    if (E_hwFail) return 0;
    int v = GetSettingInt(L"EditorDonanim", -1);
    if (v >= 0 && GetSettingInt(L"EditorDonanimSurum", 0) == 2) return v;
    static const wchar_t *TRY[3] = { L"h264_nvenc", L"h264_qsv", L"h264_amf" };
    v = 0;
    for (int i = 0; i < 3 && !v; i++) {
        wchar_t cmd[600];
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -f lavfi -i testsrc2=s=1280x720:r=30 -frames:v 20 -pix_fmt %s -c:v %s -f null -", g_tools, i == 0 ? L"yuv420p" : L"nv12", TRY[i]);
        if (RunHidden(cmd, g_tools, 20000) == 0) v = i + 1;
    }
    SaveSettingInt(L"EditorDonanim", v); SaveSettingInt(L"EditorDonanimSurum", 2);
    return v;
}
static DWORD WINAPI ExportThread(LPVOID p) {
    ExpCfg *c = (ExpCfg *)p;
    wchar_t tmp[MAX_PATH], script[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    PathJoin(script, tmp, L"videodownloader_filtre.txt");
    size_t cap = 2 << 20; char *g = (char *)malloc(cap); size_t gl = 0;
    char *ch = (char *)malloc(8192);
    if (!g || !ch) goto exportError;
#define GA(...) do { int written = snprintf(g + gl, cap - gl, __VA_ARGS__); \
    if (written < 0 || (size_t)written >= cap - gl) goto exportError; gl += written; } while (0)
    BOOL vid = !c->audioOnly;
    for (int i = 0; i < T.nv; i++) {
        VClip *v = &T.v[i]; Media *m = &M[v->m];
        double src = v->out - v->in, d = VEff(i), fd = d / 3 > 1 ? 1 : d / 3;
        BOOL rev = v->rev && !m->isImage;
        if (vid) {
            if (m->isImage) GA("[%d:v]setpts=PTS-STARTPTS", i);
            else GA("[%d:v]trim=duration=%.3f%s,setpts=(PTS-STARTPTS)/%.4f", i, src, rev ? ",reverse" : "", v->speed);
            char tag[16]; snprintf(tag, sizeof(tag), "e%d", i);
            BuildVChain(i, c->W, c->H, 0, d, ch, 8192, tag);
            GA(",%s,fps=%d", ch, c->fps);
            if (v->fin) GA(",fade=t=in:st=0:d=%.3f", fd);
            if (v->fout) GA(",fade=t=out:st=%.3f:d=%.3f", d - fd, fd);
            GA(",trim=duration=%.3f,format=yuv420p,settb=AVTB[v%d];\n", d, i);
        }
        if (m->hasAudio && !m->isImage) {
            GA("[%d:a]aformat=sample_rates=48000:channel_layouts=stereo", i);
            if (rev) GA(",areverse");
            if (v->denoise) GA(",%s", DenoiseAF());
            double sp = v->speed;
            while (sp > 2.0001) { GA(",atempo=2"); sp /= 2; }
            while (sp < 0.4999) { GA(",atempo=0.5"); sp /= 0.5; }
            if (fabs(sp - 1) > 1e-4) GA(",atempo=%.4f", sp);
            GA(",volume=%.3f,apad,atrim=duration=%.3f", v->mute ? 0.0 : v->vol, d);
            if (v->fin) GA(",afade=t=in:d=%.3f", fd);
            if (v->fout) GA(",afade=t=out:st=%.3f:d=%.3f", d - fd, fd);
            GA(",asetpts=PTS-STARTPTS[a%d];\n", i);
        } else GA("anullsrc=r=48000:cl=stereo,atrim=duration=%.3f[a%d];\n", d, i);
    }
    // birleştirme (geçişlerle)
    double curLen = VEff(0);
    char cv[16] = "v0", ca[16] = "a0";
    for (int i = 1; i < T.nv; i++) {
        double ov = Ov(i - 1);
        char nv[16], na[16]; snprintf(nv, 16, "jv%d", i); snprintf(na, 16, "ja%d", i);
        if (ov > 0) {
            int tr = T.v[i - 1].trans; if (tr < 1 || tr >= NTRANS) tr = 1;
            if (vid) GA("[%s][v%d]xfade=transition=%s:duration=%.3f:offset=%.3f[%s];\n", cv, i, TRFF[tr], ov, curLen - ov, nv);
            GA("[%s][a%d]acrossfade=d=%.3f[%s];\n", ca, i, ov, na);
            curLen += VEff(i) - ov;
        } else {
            if (vid) GA("[%s][%s][v%d][a%d]concat=n=2:v=1:a=1[%s][%s];\n", cv, ca, i, i, nv, na);
            else GA("[%s][a%d]concat=n=2:v=0:a=1[%s];\n", ca, i, na);
            curLen += VEff(i);
        }
        if (vid) lstrcpynA(cv, nv, 16);
        lstrcpynA(ca, na, 16);
    }
    double total = TotalDur();
    int inBase = T.nv + T.na;      // katman girişleri müziklerden sonra gelir
    // katmanlar (resim içinde resim, logo)
    char oa[MAXO][16]; int noa = 0;
    for (int k = 0; k < T.no; k++) {
        OClip *o = &T.o[k]; Media *m = &M[o->m];
        double d = o->out - o->in, st = o->start, fd = d / 3 > 0.6 ? 0.6 : d / 3;
        if (st >= total) continue;
        if (vid) {
            int ow = (int)(c->W * o->scale / 100.0) & ~1; if (ow < 2) ow = 2;
            { char kc[200]; KeyChain(o, kc, sizeof kc); GA("[%d:v]setpts=PTS-STARTPTS+%.3f/TB,scale=%d:-2%s,format=yuva420p", inBase + k, st, ow, kc); }
            if (o->op < 100) GA(",colorchannelmixer=aa=%.3f", o->op / 100.0);
            if (o->fin) GA(",fade=t=in:st=%.3f:d=%.3f:alpha=1", st, fd);
            if (o->fout) GA(",fade=t=out:st=%.3f:d=%.3f:alpha=1", st + d - fd, fd);
            GA("[ov%d];\n[%s][ov%d]overlay=x='W*%.3f-w/2':y='H*%.3f-h/2':enable='between(t,%.3f,%.3f)':eof_action=pass[ob%d];\n",
               k, cv, k, o->x / 100.0, o->y / 100.0, st, st + d, k);
            snprintf(cv, 16, "ob%d", k);
        }
        if (m->hasAudio && !m->isImage && o->vol > 0.001) {
            GA("[%d:a]aformat=sample_rates=48000:channel_layouts=stereo,volume=%.3f", inBase + k, o->vol);
            if (o->fin) GA(",afade=t=in:d=%.3f", fd);
            if (o->fout) GA(",afade=t=out:st=%.3f:d=%.3f", d - fd, fd);
            GA(",adelay=%d:all=1[oa%d];\n", (int)(st * 1000 + 0.5), k);
            snprintf(oa[noa++], 16, "oa%d", k);
        }
    }
    // yazılar
    if (vid) {
        for (int i = 0; i < T.nt; i++) {
            TClip *t = &T.t[i];
            wchar_t tf[MAX_PATH], nm[32]; wsprintfW(nm, L"vd_yazi%d.txt", i); PathJoin(tf, tmp, nm);
            HANDLE h = CreateFileW(tf, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
            if (h == INVALID_HANDLE_VALUE) goto exportError;
            char *u = ToUtf8(t->text);
            if (!u) { CloseHandle(h); goto exportError; }
            char *q = u; for (char *s = u; *s; s++) if (*s != '\r') *q++ = *s; *q = 0;
            BOOL textOk = WriteBytes(h, u, (DWORD)strlen(u)); free(u);
            if (!CloseHandle(h) || !textOk) goto exportError;
            wchar_t font[MAX_PATH]; GetWindowsDirectoryW(font, MAX_PATH); wcscat(font, L"\\Fonts\\"); wcscat(font, FONTFILE[t->font]);
            if (!FileExists(font)) { GetWindowsDirectoryW(font, MAX_PATH); wcscat(font, L"\\Fonts\\arialbd.ttf"); }
            char fontE[MAX_PATH * 2], tfE[MAX_PATH * 2]; Esc(font, fontE, sizeof(fontE)); Esc(tf, tfE, sizeof(tfE));
            int row = t->pos / 3, col = t->pos % 3;
            const char *x = col == 0 ? "w*0.05" : col == 1 ? "(w-text_w)/2" : "w*0.95-text_w";
            const char *y = row == 0 ? "h*0.07" : row == 1 ? "(h-text_h)/2" : "h*0.90-text_h";
            double s = t->start, e = t->start + t->dur;
            char nv[16]; snprintf(nv, 16, "tv%d", i);
            int fs = (int)((c->W < c->H ? c->W : c->H) * t->size / 100.0);
            GA("[%s]drawtext=fontfile='%s':textfile='%s':fontsize=%d:fontcolor=0x%06X:borderw=%d:bordercolor=black@0.7:line_spacing=%d:x=%s",
               cv, fontE, tfE, fs, COLRGB[t->color], t->color == 5 ? 0 : 3, fs / 6, x);
            if (t->anim == 2) GA(":y='%s+h*0.05*max(0\\,1-(t-%.3f)/0.4)'", y, s); else GA(":y=%s", y);
            if (t->anim) GA(":alpha='min(1\\,min(max(0\\,(t-%.3f)/0.4)\\,max(0\\,(%.3f-t)/0.4)))'", s, e);
            if (t->box) GA(":box=1:boxcolor=black@0.55:boxborderw=%d", fs / 3 + 4);
            GA(":enable='between(t,%.3f,%.3f)'[%s];\n", s, e, nv);
            lstrcpynA(cv, nv, 16);
        }
    }
    // müzik + ses karışımı
    for (int j = 0; j < T.na; j++) {
        double d = T.a[j].out - T.a[j].in, fd = d / 3 > 2 ? 2 : d / 3;
        GA("[%d:a]aformat=sample_rates=48000:channel_layouts=stereo,volume=%.3f", T.nv + j, T.a[j].vol);
        if (T.a[j].fin) GA(",afade=t=in:d=%.3f", fd);
        if (T.a[j].fout) GA(",afade=t=out:st=%.3f:d=%.3f", d - fd, fd);
        GA(",adelay=%d:all=1[m%d];\n", (int)(T.a[j].start * 1000 + 0.5), j);
    }
    char mixIn[64] = "";
    if (T.na) {
        if (T.na > 1) { for (int j = 0; j < T.na; j++) GA("[m%d]", j); GA("amix=inputs=%d:duration=longest:dropout_transition=0:normalize=0[mus];\n", T.na); }
        else GA("[m0]anull[mus];\n");
        if (T.duck) {
            GA("[%s]asplit[sp1][sp2];\n[mus][sp2]sidechaincompress=threshold=0.03:ratio=6:attack=20:release=500[musd];\n", ca);
            lstrcpyA(mixIn, "[sp1][musd]");
        } else snprintf(mixIn, sizeof(mixIn), "[%s][mus]", ca);
    } else snprintf(mixIn, sizeof(mixIn), "[%s]", ca);
    int nin = (T.na ? 2 : 1) + noa;
    GA("%s", mixIn); for (int k = 0; k < noa; k++) GA("[%s]", oa[k]);
    if (nin > 1) GA("amix=inputs=%d:duration=first:dropout_transition=0:normalize=0", nin); else GA("anull");
    if (T.loud) GA(",loudnorm=I=-14:TP=-1.5:LRA=11,aresample=48000");
    if (vid && c->codec == 2) GA(",anullsink"); else GA("[aout]");
    if (vid) {
        if (c->codec == 2) GA(";\n[%s]fps=12,scale=%s:flags=lanczos,split[g1][g2];[g1]palettegen=stats_mode=diff[pal];[g2][pal]paletteuse=dither=bayer:bayer_scale=4[vout]\n",
                              cv, c->W >= c->H ? "480:-2" : "-2:480");
        else GA(";\n[%s]null[vout]\n", cv);
    } else GA("\n");
    HANDLE fh = CreateFileW(script, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (fh == INVALID_HANDLE_VALUE) goto exportError;
    BOOL scriptOk = WriteBytes(fh, g, (DWORD)gl);
    if (!CloseHandle(fh) || !scriptOk) goto exportError;
    free(g); free(ch); g = ch = NULL;
#undef GA
    // komut
    size_t ccap = 32767; wchar_t *cmd = (wchar_t *)malloc(sizeof(wchar_t) * ccap);
    if (!cmd) goto exportError;
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -hide_banner -v error -y ", g_tools);
    BOOL tooLong = FALSE;
#define ADDIN(part) do { if (wcslen(cmd) + wcslen(part) + 900 > ccap) tooLong = TRUE; else wcscat(cmd, part); } while (0)
    for (int i = 0; i < T.nv && !tooLong; i++) {
        VClip *v = &T.v[i]; wchar_t part[MAX_PATH + 120];
        if (M[v->m].isImage) { char d[32]; Fmt(v->out - v->in + 0.5, d); wsprintfW(part, L"-loop 1 -framerate %d -t %S -i \"%s\" ", c->fps, d, M[v->m].path); }
        else { char a[32], b[32]; Fmt(v->in, a); Fmt(v->out, b); wsprintfW(part, L"-ss %S -to %S -i \"%s\" ", a, b, M[v->m].path); }
        ADDIN(part);
    }
    for (int j = 0; j < T.na && !tooLong; j++) {
        char a[32], b[32]; Fmt(T.a[j].in, a); Fmt(T.a[j].out, b);
        wchar_t part[MAX_PATH + 100]; wsprintfW(part, L"-ss %S -to %S -i \"%s\" ", a, b, M[T.a[j].m].path);
        ADDIN(part);
    }
    for (int k = 0; k < T.no && !tooLong; k++) {
        OClip *o = &T.o[k]; wchar_t part[MAX_PATH + 120];
        if (M[o->m].isImage) { char d[32]; Fmt(o->out - o->in, d); wsprintfW(part, L"-loop 1 -framerate %d -t %S -i \"%s\" ", c->fps, d, M[o->m].path); }
        else { char a[32], b[32]; Fmt(o->in, a); Fmt(o->out, b); wsprintfW(part, L"-ss %S -to %S -i \"%s\" ", a, b, M[o->m].path); }
        ADDIN(part);
    }
    if (tooLong) { free(cmd); free(c); PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 3); return 0; }
    size_t baseLen = wcslen(cmd);
    int hw = (c->codec == 0 || c->codec == 1) && !c->audioOnly ? HwEnc() : 0;   // ekran kartıyla kodlama: 1 NVIDIA, 2 Intel, 3 AMD
    DWORD code = 1;
    for (int attempt = 0; attempt < 2; attempt++) {
    if (attempt == 1) { if (!hw || E_expCancel) break; hw = 0; E_expPct = 0; PostMessageW(g_hwnd, WM_ED_EXPORT, 0, 0); }   // ekran kartı başaramadıysa işlemciyle tekrar
    cmd[baseLen] = 0;
    wchar_t tail[MAX_PATH * 2 + 600], venc[320];
    if (c->codec == 1) {
        if (hw == 1) wsprintfW(venc, L"-c:v hevc_nvenc -preset p5 -tune hq -rc vbr -cq %d -b:v 0 -spatial-aq 1 -temporal-aq 1 -rc-lookahead 20 -pix_fmt yuv420p -tag:v hvc1", c->crf + 3);
        else if (hw == 2) wsprintfW(venc, L"-c:v hevc_qsv -profile:v main -preset slow -global_quality %d -pix_fmt nv12 -tag:v hvc1", c->crf + 3);
        else if (hw == 3) wsprintfW(venc, L"-c:v hevc_amf -quality quality -rc qvbr -qvbr_quality_level %d -pix_fmt nv12 -tag:v hvc1", 51 - c->crf - 4);
        else wsprintfW(venc, L"-c:v libx265 -preset medium -crf %d -tag:v hvc1 -x265-params log-level=error", c->crf + 4);
    } else {
        if (hw == 1) wsprintfW(venc, L"-c:v h264_nvenc -preset p5 -tune hq -rc vbr -cq %d -b:v 0 -spatial-aq 1 -temporal-aq 1 -rc-lookahead 20 -profile:v high -pix_fmt yuv420p", c->crf);
        else if (hw == 2) wsprintfW(venc, L"-c:v h264_qsv -preset slow -global_quality %d -look_ahead 0 -profile:v high -pix_fmt nv12", c->crf);
        else if (hw == 3) wsprintfW(venc, L"-c:v h264_amf -quality quality -rc qvbr -qvbr_quality_level %d -pix_fmt nv12", 51 - c->crf - 2);
        else wsprintfW(venc, L"-c:v libx264 -preset medium -crf %d", c->crf);
    }
    if (c->audioOnly)
        wsprintfW(tail, L"-/filter_complex \"%s\" -map \"[aout]\" -c:a libmp3lame -q:a 2 -progress pipe:1 -nostats \"%s\"", script, E_expOut);
    else if (c->codec == 2)
        wsprintfW(tail, L"-/filter_complex \"%s\" -map \"[vout]\" -loop 0 -progress pipe:1 -nostats \"%s\"", script, E_expOut);
    else if (c->codec == 3)   // AV1: aynı kalitede H.264'ün yaklaşık üçte biri boyut
        wsprintfW(tail, L"-/filter_complex \"%s\" -map \"[vout]\" -map \"[aout]\" -c:v libsvtav1 -preset 7 -crf %d -pix_fmt yuv420p10le -svtav1-params tune=0 "
                        L"-c:a libopus -b:a 128k -movflags +faststart -progress pipe:1 -nostats \"%s\"", script, c->crf + 7, E_expOut);
    else
        wsprintfW(tail, L"-/filter_complex \"%s\" -map \"[vout]\" -map \"[aout]\" %s -c:a aac -b:a 192k -movflags +faststart -progress pipe:1 -nostats \"%s\"", script, venc, E_expOut);
    wcscat(cmd, tail);
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd, wrp; if (!CreatePipe(&rd, &wrp, &sa, 0)) break; SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    wchar_t logp[MAX_PATH]; PathJoin(logp, tmp, L"videodownloader_disa_aktarma.txt");
    HANDLE logf = CreateFileW(logp, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, NULL);
    STARTUPINFOW si = { sizeof(si) }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = wrp; si.hStdError = logf;
    PROCESS_INFORMATION pi;
    BOOL ok = StartPiped(cmd, CREATE_NO_WINDOW, g_tools, &si, &pi);
    if (!ok) SacKontrol(GetLastError(), 0);
    CloseHandle(wrp); if (logf != INVALID_HANDLE_VALUE) CloseHandle(logf);
    if (!ok) { CloseHandle(rd); free(cmd); free(c); PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 1); return 0; }
    TrackTask(&E_expProc, pi.hProcess, &E_expCancel, FALSE);
    char buf[4096], line[512]; int ln = 0; DWORD got;
    while (ReadFile(rd, buf, sizeof(buf), &got, NULL) && got > 0) {
        for (DWORD i = 0; i < got; i++) {
            if (buf[i] == '\n') {
                line[ln] = 0; ln = 0;
                if (!strncmp(line, "out_time_us=", 12)) {
                    double t = _atoi64(line + 12) / 1e6;
                    int pct = total > 0 ? (int)(t / total * 100) : 0; if (pct > 100) pct = 100; if (pct < 0) pct = 0;
                    if (pct != E_expPct) { E_expPct = pct; PostMessageW(g_hwnd, WM_ED_EXPORT, 0, pct); }
                }
            } else if (ln < 510) line[ln++] = buf[i];
        }
    }
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    code = 1; GetExitCodeProcess(pi.hProcess, &code); SacKontrol(0, code);
    ReleaseTask(&E_expProc); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
    if (code == 0 && FileExists(E_expOut)) break;
    if (hw) E_hwFail = 1;   // bu kodlayıcı bu oturumda başarısız: bu oturumda doğrudan işlemci (eskiden kalıcı kapatılıyordu, dışa aktarma hep yavaş kalıyordu)
    }
    free(cmd); free(c);
    if (E_expCancel) { DeleteFileW(E_expOut); PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 2); }
    else PostMessageW(g_hwnd, WM_ED_EXPORT, (code == 0 && FileExists(E_expOut)) ? 1 : 2, 0);
    return 0;
exportError:
    free(g); free(ch); free(c);
    PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 1);
    return 0;
}

// ---------- dışa aktarma: MLT motoruyla (melt.exe) — önizlemede görülenin birebir aynısı ----------
static DWORD WINAPI MeltExportThread(LPVOID p) {
    ExpCfg *c = (ExpCfg *)p;
    wchar_t tmp[MAX_PATH], proj[MAX_PATH], logp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    PathJoin(proj, tmp, L"VideoDownloader_disa_aktarma.mlt"); PathJoin(logp, tmp, L"videodownloader_disa_aktarma.txt");
    DWORD code = 1;
    int hw = (c->codec == 0 || c->codec == 1) && !c->audioOnly ? HwEnc() : 0;
    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt == 1) { if (!hw || E_expCancel) break; hw = 0; E_expPct = 0; PostMessageW(g_hwnd, WM_ED_EXPORT, 0, 0); }
        wchar_t venc[300];
        if (c->audioOnly) lstrcpyW(venc, L"f=mp3 acodec=libmp3lame aq=2 vn=1 video_off=1");
        else if (c->codec == 3) wsprintfW(venc, L"f=mp4 vcodec=libsvtav1 preset=7 crf=%d pix_fmt=yuv420p10le acodec=libopus ab=128k movflags=+faststart", c->crf + 7);
        else {
            const wchar_t *k = c->codec == 1 ? L"hevc" : L"h264", *tag = c->codec == 1 ? L" vtag=hvc1" : L"";
            if (hw == 1) wsprintfW(venc, L"vcodec=%s_nvenc preset=p5 tune=hq rc=vbr cq=%d vb=0 spatial-aq=1 temporal-aq=1 rc-lookahead=20 pix_fmt=yuv420p%s", k, c->crf + (c->codec == 1 ? 3 : 0), tag);
            else if (hw == 2) wsprintfW(venc, L"vcodec=%s_qsv preset=slow global_quality=%d look_ahead=0 pix_fmt=nv12%s%s", k, c->crf + (c->codec == 1 ? 3 : 0), c->codec == 1 ? L" profile=main" : L"", tag);
            else if (hw == 3) wsprintfW(venc, L"vcodec=%s_amf quality=quality rc=qvbr qvbr_quality_level=%d pix_fmt=nv12%s", k, 51 - c->crf - (c->codec == 1 ? 4 : 2), tag);
            else if (c->codec == 1) wsprintfW(venc, L"vcodec=libx265 preset=medium crf=%d%s", c->crf + 4, tag);
            else wsprintfW(venc, L"vcodec=libx264 preset=medium crf=%d", c->crf);
            wcscat(venc, L" f=mp4 acodec=aac ab=192k movflags=+faststart");
        }
        SYSTEM_INFO si0; GetSystemInfo(&si0); int thr = (int)si0.dwNumberOfProcessors; if (thr < 2) thr = 2; if (thr > 8) thr = 8;
        size_t cap = 4096; wchar_t *cmd = (wchar_t *)malloc(sizeof(wchar_t) * cap);
        if (!cmd) break;
        _snwprintf(cmd, cap - 1, L"\"%s\\melt.exe\" -progress \"%s\" -consumer avformat:\"%s\" %s ar=48000 channels=2 rescale=hyper real_time=-%d threads=0", EngRoot(), proj, E_expOut, venc, thr);
        cmd[cap - 1] = 0;
        SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
        HANDLE rd, wrp; if (!CreatePipe(&rd, &wrp, &sa, 0)) { free(cmd); break; } SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
        HANDLE logf = CreateFileW(logp, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
        STARTUPINFOW si = { sizeof(si) }; si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = wrp; si.hStdError = wrp;
        PROCESS_INFORMATION pi;
        BOOL ok = StartPiped(cmd, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, EngRoot(), &si, &pi);
        CloseHandle(wrp);
#ifdef VD_TEST
        { char *u = ToUtf8(cmd); TestLog(u); free(u); }
#endif
        free(cmd);
        if (!ok) { CloseHandle(rd); if (logf != INVALID_HANDLE_VALUE) CloseHandle(logf); break; }
        TrackTask(&E_expProc, pi.hProcess, &E_expCancel, FALSE);
        char buf[4096], line[600]; int ln = 0; DWORD got;
        while (ReadFile(rd, buf, sizeof(buf), &got, NULL) && got > 0) {
            for (DWORD i = 0; i < got; i++) {
                char ch = buf[i];
                if (ch == '\r' || ch == '\n') {
                    line[ln] = 0;
                    char *pc = strstr(line, "percentage:");
                    if (pc) { int pct = atoi(pc + 11); if (pct > 100) pct = 100; if (pct < 0) pct = 0; if (pct != E_expPct) { E_expPct = pct; PostMessageW(g_hwnd, WM_ED_EXPORT, 0, pct); } }
                    else if (ln > 0 && logf != INVALID_HANDLE_VALUE) { DWORD wr; line[ln++] = '\n'; WriteFile(logf, line, ln, &wr, NULL); }
                    ln = 0;
                } else if (ln < 590) line[ln++] = ch;
            }
        }
        CloseHandle(rd); if (logf != INVALID_HANDLE_VALUE) CloseHandle(logf);
        WaitForSingleObject(pi.hProcess, INFINITE);
        code = 1; GetExitCodeProcess(pi.hProcess, &code); SacKontrol(0, code);
        ReleaseTask(&E_expProc); CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        // melt bazen hata olsa da 0 döner: dosya gerçekten oluştu mu?
        WIN32_FILE_ATTRIBUTE_DATA fa; BOOL has = GetFileAttributesExW(E_expOut, GetFileExInfoStandard, &fa) && (fa.nFileSizeLow > 2048 || fa.nFileSizeHigh);
        if (code == 0 && has) break;
        code = code ? code : 1;
        if (hw) E_hwFail = 1;
#ifdef VD_TEST
        { HANDLE lf = CreateFileW(logp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
          if (lf != INVALID_HANDLE_VALUE) { static char lb[3001]; DWORD sz = GetFileSize(lf, NULL), r2 = 0; if (sz > 3000) SetFilePointer(lf, -3000, NULL, FILE_END);
            ReadFile(lf, lb, 3000, &r2, NULL); lb[r2] = 0; CloseHandle(lf); TestLog("MELT HATA GUNLUGU:"); TestLog(lb); } }
#endif
        if (E_expCancel) break;
    }
    free(c);
    if (E_expCancel) { DeleteFileW(E_expOut); PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 2); }
    else PostMessageW(g_hwnd, WM_ED_EXPORT, (code == 0 && FileExists(E_expOut)) ? 1 : 2, 0);
    return 0;
}
// ---------- kayıpsız hızlı dışa aktarma (LosslessCut gibi): yeniden kodlamadan, saniyeler içinde ----------
// Yalnızca efektsiz kesme/birleştirme projelerinde: kliplerde hız, filtre, döndürme, geçiş, belir/kaybol yok; yazı, katman, müzik yok.
static BOOL LosslessOK(void) {
    if (!T.nv || T.nt || T.no || T.na || T.loud || T.duck) return FALSE;
    const wchar_t *e0 = wcsrchr(M[T.v[0].m].path, L'.');
    for (int i = 0; i < T.nv; i++) {
        VClip *v = &T.v[i]; Media *m = &M[v->m];
        if (m->isImage) return FALSE;
        // herhangi bir efekt var mı? (ses seviyesi 1, hız 1, yakınlaştırma 100 dışında her şey 0 olmalı)
        if (v->vol != 1 || v->speed != 1 || v->zoom != 100 || v->mute || v->rot || v->flip || v->bri || v->con || v->sat || v->fin || v->fout
            || (v->trans && i < T.nv - 1) || v->fit || v->filter || v->sharp || v->blur || v->vign || v->temp || v->panx || v->pany || v->kb || v->rev || v->denoise) return FALSE;
        const wchar_t *e = wcsrchr(m->path, L'.');
        if (!e || !e0 || lstrcmpiW(e, e0) || m->w != M[T.v[0].m].w || m->h != M[T.v[0].m].h || (int)(m->fps + 0.5) != (int)(M[T.v[0].m].fps + 0.5)) return FALSE;
    }
    if (T.aspect) { double a = (double)M[T.v[0].m].w / (M[T.v[0].m].h ? M[T.v[0].m].h : 1); if (a < ProjAspect() - 0.02 || a > ProjAspect() + 0.02) return FALSE; }
    return TRUE;
}
static DWORD WINAPI LosslessThread(LPVOID p) {
    (void)p;
    wchar_t tmp[MAX_PATH], list[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); PathJoin(list, tmp, L"videodownloader_kayipsiz.txt");
    HANDLE f = CreateFileW(list, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 1); return 0; }
    const char *hd = "ffconcat version 1.0\n"; BOOL ok = WriteBytes(f, hd, (DWORD)strlen(hd));
    for (int i = 0; ok && i < T.nv; i++) {
        char *u = ToUtf8(M[T.v[i].m].path), line[MAX_PATH * 4 + 120], q[MAX_PATH * 4]; int k = 0;
        if (!u) { ok = FALSE; break; }
        for (char *c = u; *c && k < (int)sizeof(q) - 5; c++) { if (*c == '\'') { q[k++] = '\''; q[k++] = '\\'; q[k++] = '\''; q[k++] = '\''; } else q[k++] = *c; }
        q[k] = 0;
        int n = snprintf(line, sizeof(line), "file '%s'\ninpoint %.3f\noutpoint %.3f\n", q, T.v[i].in, T.v[i].out);
        ok = n > 0 && n < (int)sizeof(line) && WriteBytes(f, line, (DWORD)n); free(u);
    }
    if (!CloseHandle(f) || !ok) { DeleteFileW(list); PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 1); return 0; }
    const wchar_t *extension = wcsrchr(E_expOut, L'.');
    BOOL mp4 = extension && (!lstrcmpiW(extension, L".mp4") || !lstrcmpiW(extension, L".mov"));
    static wchar_t cmd[MAX_PATH * 3 + 256];
    wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -y -f concat -safe 0 -i \"%s\" -map 0:v:0 -map 0:a? -c copy -avoid_negative_ts make_zero %s\"%s\"",
              g_tools, list, mp4 ? L"-movflags +faststart " : L"", E_expOut);
    PostMessageW(g_hwnd, WM_ED_EXPORT, 0, 50);
    DWORD code = 1;
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi;
    if (!E_expCancel && CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, g_tools, &si, &pi)) {
        CloseHandle(pi.hThread);
        TrackTask(&E_expProc, pi.hProcess, &E_expCancel, FALSE);
        if (WaitForSingleObject(pi.hProcess, 600000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
        else { TerminateProcess(pi.hProcess, 1); WaitForSingleObject(pi.hProcess, 5000); }
        ReleaseTask(&E_expProc); CloseHandle(pi.hProcess);
        if (E_expCancel) DeleteFileW(E_expOut);
    } else if (!E_expCancel) SacKontrol(GetLastError(), 0);
    DeleteFileW(list);
    if (E_expCancel) { PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 2); return 0; }
    PostMessageW(g_hwnd, WM_ED_EXPORT, (code == 0 && FileExists(E_expOut)) ? 1 : 2, 0);
    return 0;
}
// proje kare hızı: kliplerin en yükseği (60 FPS oyun kaydı, 25 FPS bir videoyla birleşince 25'e düşmesin), en fazla 60
static double ProjFps(void) {
    double f = 0;
    for (int i = 0; i < T.nv; i++) if (!M[T.v[i].m].isImage && M[T.v[i].m].fps > f && M[T.v[i].m].fps < 121) f = M[T.v[i].m].fps;
    return f > 0 ? f : 30;
}
static void StartExportWorker(LPTHREAD_START_ROUTINE routine, ExpCfg *cfg) {
    HANDLE worker = CreateThread(NULL, 0, routine, cfg, 0, NULL);
    if (worker) CloseHandle(worker);
    else {
        free(cfg);
        PostMessageW(g_hwnd, WM_ED_EXPORT, 2, 1);
    }
}

static BOOL SelectExportPath(const wchar_t *name, const wchar_t *ext) {
    wchar_t fn[MAX_PATH];
    for (int i = 1; ext && i <= 999; i++) {
        int n = i == 1 ? _snwprintf(fn, MAX_PATH, L"%ls%ls", name, ext)
                       : _snwprintf(fn, MAX_PATH, L"%ls (%d)%ls", name, i, ext);
        if (n < 0 || n >= MAX_PATH || wcslen(g_dirE) + n + 2 > MAX_PATH) break;
        PathJoin(E_expOut, g_dirE, fn);
        if (GetFileAttributesW(E_expOut) == INVALID_FILE_ATTRIBUTES) {
            if (GetLastError() == ERROR_FILE_NOT_FOUND) return TRUE;
            break;
        }
    }
    Msg(NULL, TR(L"Dışa aktarma başarısız oldu."), MB_ICONWARNING);
    return FALSE;
}

static void Export(void) {
    if (E_exporting) { StopTask(&E_expProc, &E_expCancel, FALSE); return; }
    if (!T.nv) { Msg(NULL, TR(L"Önce zaman çizelgesine en az bir video veya fotoğraf ekle."), MB_ICONINFORMATION); return; }
    int sw = M[T.v[0].m].w, sh = M[T.v[0].m].h; double fps = ProjFps();
    int srcShort = sw < sh ? sw : sh; if (srcShort < 144) srcShort = 1080;
    int W, H; ProjWH(srcShort, &W, &H);
    const wchar_t *asp = T.aspect ? TR(ASPNAME[T.aspect]) : TR(L"ilk klibe göre");
    HMENU m = CreatePopupMenu(), q = CreatePopupMenu(), h5 = CreatePopupMenu(), a1 = CreatePopupMenu();
    wchar_t src[120]; wsprintfW(src, TR(L"MP4 – kaynak kalitesi (%dx%d)"), W, H);
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, asp);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, 1, src);
    AppendMenuW(m, MF_STRING, 2, TR(L"MP4 – 1080p (YouTube, Instagram, TikTok)"));
    AppendMenuW(m, MF_STRING, 3, TR(L"MP4 – 720p (küçük dosya)"));
    AppendMenuW(m, MF_STRING, 4, TR(L"MP4 – 4K"));
    AppendMenuW(h5, MF_STRING, 6, L"1080p");
    AppendMenuW(h5, MF_STRING, 7, L"4K");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)h5, TR(L"MP4 – H.265 (yarı boyut, yeni cihazlar)"));
    AppendMenuW(a1, MF_STRING, 13, TR(L"Kaynak kalitesi"));
    AppendMenuW(a1, MF_STRING, 14, L"1080p");
    AppendMenuW(a1, MF_STRING, 15, L"4K");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)a1, TR(L"MP4 – AV1 (en küçük dosya; YouTube'a yüklemeye uygun, dışa aktarma daha uzun sürer)"));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    BOOL lossOk = LosslessOK();
    AppendMenuW(m, MF_STRING | (lossOk ? 0 : MF_GRAYED), 9, lossOk ? TR(L"Kayıpsız ve anında – yeniden kodlamadan (kalite hiç düşmez; kesimler en yakın anahtar kareye denk gelir)")
                                                              : TR(L"Kayıpsız ve anında – yalnızca efektsiz kesme/birleştirme projelerinde"));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, 8, TR(L"GIF (sessiz, kısa klipler için)"));
    AppendMenuW(m, MF_STRING, 5, TR(L"Sadece ses – MP3"));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(q, MF_STRING | (E_quality == 0 ? MF_CHECKED : 0), 10, TR(L"Yüksek (büyük dosya)"));
    AppendMenuW(q, MF_STRING | (E_quality == 1 ? MF_CHECKED : 0), 11, TR(L"Normal (önerilen)"));
    AppendMenuW(q, MF_STRING | (E_quality == 2 ? MF_CHECKED : 0), 12, TR(L"Küçük dosya"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)q, TR(L"Video kalitesi"));
    RECT br; GetWindowRect(E_b[13], &br);
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, br.right, br.bottom + 2, 0, g_hwnd, NULL);
    DestroyMenu(m);
    if (c >= 10 && c <= 12) { E_quality = c - 10; SaveSettingInt(L"EditorKalite", E_quality); Export(); return; }
    if (!c) return;
    if (c == 9) {
        SYSTEMTIME st9; GetLocalTime(&st9);
        wchar_t def9[MAX_PATH], name9[MAX_PATH];
        wsprintfW(def9, TR(L"Kesilmiş video %04d-%02d-%02d %02d.%02d"), st9.wYear, st9.wMonth, st9.wDay, st9.wHour, st9.wMinute);
        if (!AskName(NULL, TR(L"Dosyanın adı (\"Düzenlenenler\" bölümüne kaydedilir):"), def9, name9)) return;
        SHCreateDirectoryExW(NULL, g_dirE, NULL);
        const wchar_t *ext9 = wcsrchr(M[T.v[0].m].path, L'.');
        if (!SelectExportPath(name9, ext9)) return;
        if (E_playing) PlayPause();
        E_exporting = 1; E_expPct = 0; E_expCancel = FALSE;
        SetWindowTextW(E_b[13], TR(L"  Kaydediliyor...")); InvalidateRect(E_b[13], NULL, FALSE);
        SetStatusText(TR(L"Kayıpsız kaydediliyor (yeniden kodlama yok)..."));
        StartExportWorker(LosslessThread, NULL);
        return;
    }
    BOOL audioOnly = (c == 5);
    int codec = (c == 6 || c == 7) ? 1 : c == 8 ? 2 : (c >= 13 && c <= 15) ? 3 : 0;
    int ss = c == 2 || c == 6 || c == 14 ? 1080 : c == 3 ? 720 : c == 4 || c == 7 || c == 15 ? 2160 : c == 8 ? 480 : srcShort;
    ProjWH(ss, &W, &H);
    int ifps = (int)(fps + 0.5); if (ifps < 10) ifps = 30; if (ifps > 60) ifps = 60;
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t def[MAX_PATH], name[MAX_PATH];
    wsprintfW(def, audioOnly ? TR(L"Düzenlenmiş ses %04d-%02d-%02d %02d.%02d") : TR(L"Düzenlenmiş video %04d-%02d-%02d %02d.%02d"), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    if (!AskName(NULL, TR(L"Dosyanın adı (\"Düzenlenenler\" bölümüne kaydedilir):"), def, name)) return;
    SHCreateDirectoryExW(NULL, g_dirE, NULL);
    const wchar_t *ext = audioOnly ? L".mp3" : codec == 2 ? L".gif" : L".mp4";
    if (!SelectExportPath(name, ext)) return;
    if (E_playing) PlayPause();
    ExpCfg *cfg = (ExpCfg *)malloc(sizeof(ExpCfg));
    if (!cfg) { Msg(NULL, TR(L"Dışa aktarma başarısız oldu."), MB_ICONWARNING); return; }
    cfg->W = W; cfg->H = H; cfg->fps = ifps; cfg->audioOnly = audioOnly; cfg->codec = codec;
    cfg->crf = E_quality == 0 ? 19 : E_quality == 1 ? 23 : 28;
    E_exporting = 1; E_expPct = 0; E_expCancel = FALSE;
    SetWindowTextW(E_b[13], TR(L"  İptal  (%0)")); InvalidateRect(E_b[13], NULL, FALSE);
    SetStatusText(TR(L"Dışa aktarılıyor..."));
    if (E_eng && codec != 2) {   // motorla: önizlemenin birebir aynısı
        wchar_t tmp[MAX_PATH], proj[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); PathJoin(proj, tmp, L"VideoDownloader_disa_aktarma.mlt");
        MW_short = W < H ? W : H; BOOL okw = WriteMltFull(proj); MW_short = 1080;
        if (okw) { StartExportWorker(MeltExportThread, cfg); return; }
    }
    StartExportWorker(ExportThread, cfg);
}
void EdOnExport(WPARAM w, LPARAM l) {
    if (w == 0) {
        wchar_t t[64]; wsprintfW(t, TR(L"  İptal  (%%%d)"), (int)l); SetWindowTextW(E_b[13], t); InvalidateRect(E_b[13], NULL, FALSE);
        wchar_t s[256]; wsprintfW(s, TR(L"Dışa aktarılıyor... %%%d"), (int)l); SetStatusText(s);
        return;
    }
    E_exporting = 0;
    SetWindowTextW(E_b[13], TR(L"  Dışa aktar  ▾")); InvalidateRect(E_b[13], NULL, FALSE);
    if (w == 1) {
        wchar_t s[MAX_PATH + 128]; wsprintfW(s, TR(L"Hazır: %s"), E_expOut); SetStatusText(s);
        LibRefresh();
#ifdef VD_TEST
        TestLog("dışa aktarma bitti"); return;
#endif
        if (Msg(NULL, TR(L"Dosya hazır ve \"Düzenlenenler\" bölümüne kaydedildi.\n\nŞimdi açmak ister misin?"), MB_YESNO | MB_ICONINFORMATION) == IDYES) {
            const wchar_t *e = wcsrchr(E_expOut, L'.');
            if (e && !lstrcmpiW(e, L".gif")) ShellExecuteW(g_hwnd, L"open", E_expOut, NULL, NULL, SW_SHOWNORMAL);
            else {
                PItem it; lstrcpynW(it.path, E_expOut, MAX_PATH);
                const wchar_t *bs = wcsrchr(E_expOut, L'\\'); lstrcpynW(it.name, bs ? bs + 1 : E_expOut, MAX_PATH);
                wchar_t *dot = wcsrchr(it.name, L'.'); if (dot) *dot = 0;
                OpenPlayer(&it, 1, 0, it.name);
            }
        }
    } else {
        SetStatusText(l == 2 ? TR(L"Dışa aktarma iptal edildi.") : TR(L"Dışa aktarma başarısız oldu."));
        if (l == 3) Msg(NULL, TR(L"Zaman çizelgesinde çok fazla klip var. Daha az klip ile tekrar dene."), MB_ICONWARNING);
        else if (l != 2) {
            wchar_t logp[MAX_PATH], tmp[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); PathJoin(logp, tmp, L"videodownloader_disa_aktarma.txt");
            char b[900] = ""; HANDLE h = CreateFileW(logp, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            if (h != INVALID_HANDLE_VALUE) { DWORD rd = 0; ReadFile(h, b, 850, &rd, NULL); b[rd] = 0; CloseHandle(h); }
            wchar_t wb[900]; MultiByteToWideChar(CP_UTF8, 0, b, -1, wb, 900);
            wchar_t msg[1200]; _snwprintf(msg, 1199, TR(L"Dışa aktarılamadı. Kliplerden biri bozuk ya da silinmiş olabilir.\n\nAyrıntı:\n%s"), wb[0] ? wb : TR(L"(bilgi yok)"));
            Msg(NULL, msg, MB_ICONWARNING);
            HataBildir(L"Dışa aktarma başarısız", wb);
        }
    }
}
BOOL EdBusy(void) { return E_exporting; }

// ---------- proje menüsü ----------
static void SaveProjectAs(BOOL ask) {
    if (!ask && E_projFile[0]) {
        if (WriteProject(E_projFile)) SetStatusText(TR(L"Proje kaydedildi."));
        else Msg(NULL, TR(L"Proje dosyası yazılamadı."), MB_ICONWARNING);
        return;
    }
    OPENFILENAMEW of; wchar_t file[MAX_PATH]; memset(&of, 0, sizeof(of));
    lstrcpynW(file, E_projFile[0] ? E_projFile : TR(L"Projem.vdproje"), MAX_PATH);
    of.lStructSize = sizeof(of); of.hwndOwner = g_hwnd; of.lpstrFilter = TR(L"VideoDownloader projesi\0*.vdproje\0\0");
    of.lpstrFile = file; of.nMaxFile = MAX_PATH; of.lpstrInitialDir = g_dirE; of.lpstrDefExt = L"vdproje";
    of.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST; of.lpstrTitle = TR(L"Projeyi kaydet");
    if (GetSaveFileNameW(&of)) {
        if (!WriteProject(file)) { Msg(NULL, TR(L"Proje dosyası yazılamadı."), MB_ICONWARNING); return; }
        lstrcpynW(E_projFile, file, MAX_PATH);
        SetStatusText(TR(L"Proje kaydedildi."));
    }
}
static volatile LONG S_busy; static void EdAutoSubs(int big); static int SubLang(void); static const wchar_t *SubLangName(int i);
static void ProjectMenu(void) {
    HMENU m = CreatePopupMenu(), ma = CreatePopupMenu(), ms = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, TR(L"Yeni proje"));
    AppendMenuW(m, MF_STRING, 3, TR(L"Proje aç..."));
    AppendMenuW(m, MF_STRING, 2, TR(L"Projeyi kaydet\tCtrl+S"));
    AppendMenuW(m, MF_STRING, 5, TR(L"Farklı kaydet..."));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    for (int i = 0; i < 6; i++) AppendMenuW(ma, MF_STRING | (T.aspect == i ? MF_CHECKED : 0), 20 + i, TR(ASPNAME[i]));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)ma, TR(L"Görüntü oranı"));
    AppendMenuW(ms, MF_STRING | (T.loud ? MF_CHECKED : 0), 30, TR(L"Ses seviyesini eşitle (YouTube standardı, -14 LUFS)"));
    AppendMenuW(ms, MF_STRING | (T.duck ? MF_CHECKED : 0) | (E_eng ? MF_GRAYED : 0), 31, E_eng ? TR(L"Konuşma olunca müziği otomatik kıs (profesyonel motor kapalıyken)") : TR(L"Konuşma olunca müziği otomatik kıs"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)ms, TR(L"Ses ayarları (dışa aktarmada)"));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    if (S_busy) AppendMenuW(m, MF_STRING, 42, TR(L"Otomatik altyazıyı durdur"));
    else {
        HMENU mw = CreatePopupMenu();
        AppendMenuW(mw, MF_STRING, 40, TR(L"En doğru (önerilen, ilk kullanımda ~550 MB model iner)"));
        AppendMenuW(mw, MF_STRING, 41, TR(L"Hızlı (ilk kullanımda ~180 MB model iner)"));
        AppendMenuW(mw, MF_SEPARATOR, 0, NULL);
        for (int i = 0; i < 15; i++) { wchar_t ln[160]; _snwprintf(ln, 159, TR(L"Konuşma dili: %s"), SubLangName(i)); ln[159] = 0; AppendMenuW(mw, MF_STRING | (SubLang() == i ? MF_CHECKED : 0), 50 + i, ln); }
        AppendMenuW(m, MF_POPUP | (T.nv || T.na ? 0 : MF_GRAYED), (UINT_PTR)mw, TR(L"Otomatik altyazı (konuşmayı yazıya dök)"));
    }
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, 4, TR(L"Önizlemedeki kareyi resim olarak kaydet (PNG)"));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (E_eng ? MF_CHECKED : 0), 7, TR(L"Profesyonel video motoru (Shotcut motoru: önizleme = dışa aktarma, saydam yeşil ekran)"));
    AppendMenuW(m, MF_STRING, 6, TR(L"Shotcut'ta aç (çoklu iz, anahtar kare, otomatik altyazı...)"));
    RECT br; GetWindowRect(E_b[12], &br);
    int c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL);
    DestroyMenu(m);
    if (c == 1) {
        if ((T.nv || T.na || T.nt || T.no) && Msg(NULL, TR(L"Zaman çizelgesi temizlensin mi?\n\n(Videoların silinmez; Geri al ile geri getirebilirsin.)"), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        PushUndo(); memset(&T, 0, sizeof(T)); selType = 0; selIdx = -1; playhead = 0; E_projFile[0] = 0; Changed(); UpdateProps(); UpdateOverlay(); SyncOvl(TRUE); Relayout();
    } else if (c == 2) SaveProjectAs(FALSE);
    else if (c == 5) SaveProjectAs(TRUE);
    else if (c == 3) {
        OPENFILENAMEW of; wchar_t file[MAX_PATH]; memset(&of, 0, sizeof(of)); file[0] = 0;
        of.lStructSize = sizeof(of); of.hwndOwner = g_hwnd; of.lpstrFilter = TR(L"VideoDownloader projesi\0*.vdproje\0\0");
        of.lpstrFile = file; of.nMaxFile = MAX_PATH; of.lpstrInitialDir = g_dirE; of.Flags = OFN_FILEMUSTEXIST; of.lpstrTitle = TR(L"Proje aç");
        if (GetOpenFileNameW(&of)) {
            PushUndo();
            if (ReadProject(file)) { lstrcpynW(E_projFile, file, MAX_PATH); selType = 0; selIdx = -1; playhead = 0; FitZoom(); Changed(); UpdateProps(); Relayout(); SeekTo(0); SetStatusText(TR(L"Proje açıldı.")); }
            else {
                wchar_t message[MAX_PATH + 128];
                wsprintfW(message, TR(L"Bu dosya açılamadı:\n%s"), file);
                Msg(NULL, message, MB_ICONWARNING);
            }
        }
    } else if (c >= 20 && c <= 25) { PushUndo(); T.aspect = c - 20; Changed(); Relayout(); SeekTo(playhead); }
    else if (c == 6) EdOpenInPro();
    else if (c == 7) {
        if (E_eng) {
            if (E_playing) PlayPause();
            SaveSettingInt(L"EditorMotor", 0); E_eng = 0; EngClose(); E_previewDirty = TRUE; InvalidateRect(E_video, NULL, TRUE);
            EnsureMpv(); RebuildPreview(); SeekTo(playhead); SetStatusText(TR(L"Basit önizleme kullanılıyor."));
        } else ProInstallEngine();
    }
    else if (c == 40 || c == 41) EdAutoSubs(c == 40);
    else if (c == 42) EdAutoSubs(1);
    else if (c >= 50 && c < 65) SaveSettingInt(L"AltyaziDil", c - 50);
    else if (c == 30) { PushUndo(); T.loud = !T.loud; Changed(); }
    else if (c == 31) { PushUndo(); T.duck = !T.duck; Changed(); }
    else if (c == 4) {
        if ((!E_mpv && !E_eng) || !T.nv) { Msg(NULL, TR(L"Önizlemede gösterilen bir kare yok."), MB_ICONINFORMATION); return; }
        SYSTEMTIME st; GetLocalTime(&st);
        wchar_t nm[MAX_PATH], out[MAX_PATH]; wsprintfW(nm, TR(L"Kare %04d-%02d-%02d %02d.%02d.%02d.png"), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        SHCreateDirectoryExW(NULL, g_dirE, NULL); PathJoin(out, g_dirE, nm);
        if (E_eng) EngSaveFrame(out);
        else { char *u = ToUtf8(out); MpvCmdH(E_mpv, "screenshot-to-file", u, "video", NULL, NULL); free(u); Sleep(300); }
        if (FileExists(out)) {
            wchar_t s[MAX_PATH + 128]; wsprintfW(s, TR(L"Kare kaydedildi: %s"), out); SetStatusText(s);
            wchar_t args[MAX_PATH + 32]; wsprintfW(args, L"/select,\"%s\"", out);
            ExplorerOpen(args);
        } else SetStatusText(TR(L"Kare kaydedilemedi."));
    }
}

// ---------- oluşturma / yerleşim / boyama ----------
static LRESULT CALLBACK VidProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (h == E_video && E_eng) {
        if (m == WM_ENG_FRAME) { HDC dc = GetDC(h); RECT r; GetClientRect(h, &r); EngPaint(dc, &r); ReleaseDC(h, dc); return 0; }
        if (m == WM_PAINT) { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r); if (EngLoaded()) EngPaint(dc, &r); else FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH)); EndPaint(h, &ps); return 0; }
        if (m == WM_ERASEBKGND) return 1;
        if (m == WM_TIMER && w == 1) { if (E_previewDirty && E_visible) RebuildPreview(); return 0; }
        if (m == WM_TIMER && w == 2) {
            if (!E_playing) { KillTimer(h, 2); return 0; }
            playhead = EngPos(); InvalTime();
            if (playhead >= TimelineEnd() - 1.5 / ProjFps()) { E_playing = 0; EngPlay(FALSE); SetPlayBtn(); KillTimer(h, 2); }
            return 0;
        }
    }
    if (m == WM_ERASEBKGND) { RECT r; GetClientRect(h, &r); FillRect((HDC)w, &r, (HBRUSH)GetStockObject(BLACK_BRUSH)); return 1; }
    if (m == WM_LBUTTONDOWN) { PlayPause(); return 0; }
    return DefWindowProcW(h, m, w, l);
}

#ifdef VD_TEST
void EdTestLoad(const wchar_t *path) { PushUndo(); if (ReadProject(path)) { selType = 0; selIdx = -1; playhead = 0; Changed(); UpdateProps(); Relayout(); FitZoom(); SeekTo(0); } }
void EdTestLossless(const wchar_t *outPath) {
    char b[64]; snprintf(b, 64, "LosslessOK=%d nv=%d", LosslessOK(), T.nv); TestLog(b);
    if (!LosslessOK() || E_exporting) return;
    lstrcpynW(E_expOut, outPath, MAX_PATH); E_exporting = 1;
    StartExportWorker(LosslessThread, NULL);
}
void EdTestClear(void) { T.nv = T.na = T.nt = T.no = 0; selType = 0; selIdx = -1; Changed(); Relayout(); }
void EdTestOvlKey(const wchar_t *path) {
    playhead = 1; AddOverlayFile(path);
    if (T.no) { OClip *o = &T.o[T.no - 1]; o->key = 1; o->ksim = 25; o->x = 50; o->y = 55; o->scale = 60; o->start = 1; selType = 4; selIdx = T.no - 1; Changed(); UpdateProps(); SeekTo(3); }
}
void EdTestKf(int i, int z1, int x1, int y1, int z2, int x2, int y2) { if (i >= 0 && i < T.nv) { VClip *c = &T.v[i]; c->kb = 3; c->zoom = z1; c->panx = x1; c->pany = y1; c->zoom2 = z2; c->panx2 = x2; c->pany2 = y2; c->ease = 1; Changed(); } }
void EdTestTrim(int i, double in, double out) { if (i >= 0 && i < T.nv) { T.v[i].in = in; T.v[i].out = out; Changed(); Relayout(); } }
void EdTestExport(int codec, int shortSide, int audioOnly, const wchar_t *outPath) {
    if (!T.nv || E_exporting) return;
    int W, H; ProjWH(shortSide, &W, &H);
    lstrcpynW(E_expOut, outPath, MAX_PATH);
    ExpCfg *cfg = (ExpCfg *)malloc(sizeof(ExpCfg));
    if (!cfg) { Msg(NULL, TR(L"Dışa aktarma başarısız oldu."), MB_ICONWARNING); return; }
    double fps = ProjFps(); int ifps = (int)(fps + 0.5); if (ifps < 10) ifps = 30; if (ifps > 60) ifps = 60;
    cfg->W = W; cfg->H = H; cfg->fps = ifps; cfg->audioOnly = audioOnly; cfg->codec = codec; cfg->crf = 23;
    E_exporting = 1; E_expPct = 0; E_expCancel = FALSE;
    if (E_eng && codec != 2) {
        wchar_t tmp[MAX_PATH], proj[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); PathJoin(proj, tmp, L"VideoDownloader_disa_aktarma.mlt");
        MW_short = W < H ? W : H; WriteMltFull(proj); MW_short = 1080;
        StartExportWorker(MeltExportThread, cfg); return;
    }
    StartExportWorker(ExportThread, cfg);
}
// test: motoru zorla aç (ENG komutu) ve önizleme konumundaki kareyi bildir
void EdTestEngine(int on) { SaveSettingInt(L"EditorMotor", on); if (on) EdEngineReady(); }
void EdTestEngState(void) { char b[200]; snprintf(b, sizeof b, "ENG state eng=%d loaded=%d len=%d pos=%.3f shown=%d playhead=%.3f", E_eng, EngLoaded(), EngLength(), EngPos(), EngShownFrame(), playhead); TestLog(b); }
void EdTestSeek(double t) { SeekTo(t); }
void EdTestText(const wchar_t *txt) { TClip c; memset(&c, 0, sizeof(c)); lstrcpynW(c.text, txt, 256); c.start = 0.5; c.dur = 5; c.size = 8; c.pos = 7; c.box = 1; c.anim = 1; c.color = 1; T.t[T.nt++] = c; Changed(); Relayout(); }
void EdTestFx(int j, int fx, int amt) { if (j < 0 || j >= T.nv || fx <= 0 || fx >= NFX) return; for (int q = 0; q < 4; q++) if (!T.v[j].fx[q]) { T.v[j].fx[q] = fx; T.v[j].fxa[q] = amt; break; } selType = 1; selIdx = j; P_tab[1] = 1; Changed(); UpdateProps(); }
void EdTestKfv(int ty, int j, const char *name, double t, double v) {
    static const struct { const char *n; int k; } KN[] = { { "bri", K_BRI }, { "con", K_CON }, { "sat", K_SAT }, { "temp", K_TEMP }, { "blur", K_BLUR }, { "vign", K_VIGN }, { "vol", K_VOL },
                                                         { "fx0", K_FX0 }, { "fx1", K_FX1 }, { "ox", K_OX }, { "oy", K_OY }, { "oscale", K_OSCALE }, { "oop", K_OOP } };
    int key = 0; for (int q = 0; q < (int)(sizeof KN / sizeof KN[0]); q++) if (!strcmp(KN[q].n, name)) key = KN[q].k;
    if (!KfKey(ty, key)) return;
    PushUndo();
    if (ty == 1 && j >= 0 && j < T.nv) KfSet(T.v[j].kf, &T.v[j].nkf, key, t, v);
    else if (ty == 4 && j >= 0 && j < T.no) KfSet(T.o[j].kf, &T.o[j].nkf, key, t, v);
    selType = ty; selIdx = j; Changed(); UpdateProps();
}
void EdTestTrk(int ty, int j, int r) { if (ty >= 2 && ty <= 4 && j >= 0 && j < SpN(ty)) { PushUndo(); *SpTrk(ty, j) = r; Changed(); char b[200]; snprintf(b, sizeof b, "EDTRK rows: muzik=%d yazi=%d katman=%d tlH=%d", TrkRows(2), TrkRows(3), TrkRows(4), TLTotalH()); TestLog(b); } }
void EdTestTrans(int i, int tr) { if (i >= 0 && i < T.nv) { T.v[i].trans = tr; T.v[i].tdur = 1; Changed(); Relayout(); } }
void EdTestSnap(const wchar_t *out) {   // önizleme penceresinin ekrandaki görüntüsünü BMP olarak kaydet
    RECT r; GetClientRect(E_video, &r); int w = r.right, h = r.bottom; if (w <= 0 || h <= 0) return;
    HDC sdc = GetDC(E_video), mdc = CreateCompatibleDC(sdc);
    BITMAPINFO bi = { 0 }; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 24;
    void *bits = NULL; HBITMAP bm = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    HGDIOBJ old = SelectObject(mdc, bm);
    if (E_eng) EngPaint(mdc, &r); else BitBlt(mdc, 0, 0, w, h, sdc, 0, 0, SRCCOPY);
    GdiFlush();
    int stride = ((w * 3 + 3) & ~3); DWORD sz = stride * h;
    BITMAPFILEHEADER fh = { 0 }; fh.bfType = 0x4D42; fh.bfOffBits = sizeof(fh) + sizeof(bi.bmiHeader); fh.bfSize = fh.bfOffBits + sz;
    HANDLE f = CreateFileW(out, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) { DWORD wr; WriteFile(f, &fh, sizeof fh, &wr, NULL); WriteFile(f, &bi.bmiHeader, sizeof bi.bmiHeader, &wr, NULL); WriteFile(f, bits, sz, &wr, NULL); CloseHandle(f); }
    SelectObject(mdc, old); DeleteObject(bm); DeleteDC(mdc); ReleaseDC(E_video, sdc);
}
void EdTestPlay(void) { PlayPause(); }
static int TS = 0;
static void CALLBACK TestTick(HWND h, UINT m, UINT_PTR id, DWORD t) {
    (void)h; (void)m; (void)t;
    if (!T.nv) { KillTimer(NULL, id); return; }
    switch (TS++) {
    case 0: selType = 1; selIdx = 0; P_tab[1] = 0; UpdateProps(); InvalidateRect(E_tl, NULL, FALSE); break;
    case 1: P_tab[1] = 1; UpdateProps(); break;
    case 2: P_tab[1] = 2; UpdateProps(); break;
    case 3: P_tab[1] = 3; UpdateProps(); break;
    case 4: P_tab[1] = 1; T.v[0].filter = 3; T.v[0].vign = 60; T.v[0].sat = 30; Changed(); UpdateProps(); SeekTo(30); break;
    case 5: T.aspect = 2; T.v[0].fit = 1; P_tab[1] = 0; Changed(); Relayout(); UpdateProps(); SeekTo(30); break;
    case 6: { TClip c; memset(&c, 0, sizeof(c)); lstrcpyW(c.text, L"Deneme yazısı ğüşıöç"); c.start = 28; c.dur = 6; c.size = 8; c.pos = 7; c.box = 1; c.anim = 1; c.color = 1;
              T.t[T.nt++] = c; selType = 3; selIdx = T.nt - 1; P_tab[3] = 0; Changed(); UpdateProps(); SeekTo(31); break; }
    case 7: P_tab[3] = 1; UpdateProps(); break;
    case 8: { OClip o; memset(&o, 0, sizeof(o)); o.m = T.v[0].m; o.in = 60; o.out = 70; o.start = 29; o.x = 70; o.y = 25; o.scale = 40; o.op = 100;
              T.o[T.no++] = o; selType = 4; selIdx = T.no - 1; Changed(); UpdateProps(); SeekTo(31); break; }
    case 9: T.aspect = 0; T.v[0].fit = 0; Changed(); Relayout(); SeekTo(31); break;
    default: KillTimer(NULL, id); break;
    }
}
#endif
void EdCreate(HWND h) {
    WNDCLASSW wc = { 0 }; wc.hInstance = GetModuleHandleW(NULL); wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpfnWndProc = TLProc; wc.lpszClassName = L"VDTimeline"; wc.style = CS_DBLCLKS; RegisterClassW(&wc);
    wc.style = 0; wc.lpfnWndProc = VidProc; wc.lpszClassName = L"VDEdVideo"; RegisterClassW(&wc);
    wc.lpfnWndProc = PropsProc; wc.lpszClassName = L"VDProps"; RegisterClassW(&wc);
    E_tl = CreateWindowW(L"VDTimeline", L"", WS_CHILD | WS_TABSTOP, 0, 0, 10, 10, h, (HMENU)ID_E_TL, NULL, NULL);
    E_video = CreateWindowW(L"VDEdVideo", L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 10, 10, h, NULL, NULL, NULL);
    E_ovw = CreateWindowW(L"VDEdVideo", L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, E_video, NULL, NULL, NULL);
    E_props = CreateWindowW(L"VDProps", L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 10, 10, h, NULL, NULL, NULL);
    const wchar_t *lab[NBTN_E] = { TR(L"  Video"), TR(L"  Müzik"), TR(L"  Yazı"), TR(L"  Katman"), TR(L"  Oynat"), TR(L"  Böl"), TR(L"  Sil"),
                                   L"", L"", L"", L"", L"", TR(L"  Proje  ▾"), TR(L"  Dışa aktar  ▾") };
    for (int i = 0; i < NBTN_E; i++) { E_b[i] = Btn(h, lab[i], ID_E_ADDV + i, 0, 0, 10, 10); BtnStyle(E_b[i], i == 13 ? BST_GREEN : BST_GRAY, TRUE); }
    BtnStyle(E_b[6], BST_DANGER, TRUE); BtnStyle(E_b[12], BST_DROP, TRUE);
    BtnOn(E_b[11], TRUE);
    AddTip(E_b[0], TR(L"Ana video izine video veya fotoğraf ekle")); AddTip(E_b[1], TR(L"Arka plan müziği ya da ses ekle"));
    AddTip(E_b[2], TR(L"Yazı ekle (T)")); AddTip(E_b[3], TR(L"Logo, resim ya da küçük video ekle (resim içinde resim)"));
    AddTip(E_b[5], TR(L"Kırmızı çizginin olduğu yerden böl (S)")); AddTip(E_b[6], TR(L"Seçili klibi sil (Delete)"));
    AddTip(E_b[7], TR(L"Geri al (Ctrl+Z)")); AddTip(E_b[8], TR(L"Yinele (Ctrl+Y)")); AddTip(E_b[9], TR(L"Yakınlaştır (Ctrl + tekerlek)")); AddTip(E_b[10], TR(L"Uzaklaştır"));
    AddTip(E_b[11], TR(L"Yapışma: klipler birbirine, işaretlere ve kırmızı çizgiye yapışır"));
    AddTip(E_b[4], TR(L"Önizlemeyi oynat / duraklat (Boşluk)"));
    AddTip(E_b[12], TR(L"Yeni proje, proje aç, kaydet"));
    AddTip(E_b[13], TR(L"Videoyu MP4 (H.264/H.265), GIF ya da MP3 olarak kaydet"));
    AddTip(E_tl, TR(L"Zaman çizelgesi: klipleri sürükle, kenarlarından kırp, kırmızı çizgiyi tıklayarak konumlan"));
    for (int i = 0; i < 4; i++) { PT[i] = Btn(E_props, L"", ID_PT0 + i, 0, 0, 10, 10); BtnStyle(PT[i], BST_FILTER, TRUE); ShowWindow(PT[i], SW_HIDE); }
    for (int i = 0; i < MAXPR; i++) {
        PE[i] = CreateWindowW(L"EDIT", L"", WS_CHILD | ES_CENTER | ES_AUTOHSCROLL, 0, 0, 10, 10, E_props, (HMENU)(INT_PTR)(ID_PE0 + i), NULL, NULL);
        SendMessageW(PE[i], WM_SETFONT, (WPARAM)g_fSmall, TRUE);
        PB[i] = Btn(E_props, L"", ID_PB0 + i, 0, 0, 10, 10); BtnStyle(PB[i], BST_GRAY, TRUE); ShowWindow(PB[i], SW_HIDE);
    }
    PE_text = CreateWindowW(L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 10, 10, E_props, (HMENU)ID_PTEXT, NULL, NULL);
    SendMessageW(PE_text, WM_SETFONT, (WPARAM)g_fNorm, TRUE); SendMessageW(PE_text, EM_SETLIMITTEXT, 250, 0);
    wchar_t *la = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) {
        wsprintfW(E_proj, L"%s\\VideoDownloader\\editor_projesi.txt", la);
        wsprintfW(E_cache, L"%s\\VideoDownloader\\editor_onbellek", la);
        CoTaskMemFree(la);
    }
    E_quality = GetSettingInt(L"EditorKalite", 1); if (E_quality < 0 || E_quality > 2) E_quality = 1;
    ReadProject(E_proj);
#ifdef VD_TEST
    wcscat(E_proj, L".test");
    (void)TestTick;
#endif
    EdShow(FALSE);
}
void EdLayout(int w, int h) {
    int y = S(66), x = S(24);
    int gap[NBTN_E] = { 6, 6, 6, 14, 6, 4, 14, 4, 14, 4, 4, 6, 8, 0 };
    int bw13 = S(176), bw12 = BtnFitWidth(E_b[12]);
    MoveWindow(E_b[13], w - S(24) - bw13, y + S(2), bw13, S(40), TRUE);
    MoveWindow(E_b[12], w - S(24) - bw13 - S(8) - bw12, y + S(2), bw12, S(40), TRUE);
    int limit = w - S(24) - bw13 - S(8) - bw12 - S(16);
    for (int i = 0; i < 12; i++) {
        int bw = (i >= 5) ? S(40) : BtnFitWidth(E_b[i]);
        if (i == 4) bw = S(112);
        if (x + bw > limit) { ShowWindow(E_b[i], SW_HIDE); continue; }
        ShowWindow(E_b[i], E_visible ? SW_SHOW : SW_HIDE);
        MoveWindow(E_b[i], x, y + S(2), bw, S(40), TRUE); x += bw + S(gap[i]);
    }
    int tlH = TL_TOTAL_H; E_lastTLH = tlH;
    int tlY = h - S(32) - S(10) - tlH;
    MoveWindow(E_tl, S(24), tlY, w - S(48), tlH, TRUE);
    int propW = S(360);
    int top = S(128), bottom = tlY - S(34);
    SetRect(&E_areaR, S(24), top, w - S(24) - propW - S(16), tlY - S(4));
    int vw = E_areaR.right - E_areaR.left, vh = bottom - top;
    double asp = ProjAspect();
    int fw = vw, fh = (int)(fw / asp); if (fh > vh) { fh = vh; fw = (int)(fh * asp); }
    if (fw < 16) fw = 16; if (fh < 16) fh = 16;
    SetRect(&E_videoR, E_areaR.left + (vw - fw) / 2, top, E_areaR.left + (vw - fw) / 2 + fw, top + fh);
    MoveWindow(E_video, E_videoR.left, E_videoR.top, fw, fh, TRUE);
    // önizleme kare boyutu: en fazla 960x540 içine sığdır
    int pw = 960, ph = (int)(960 / asp); if (ph > 540) { ph = 540; pw = (int)(540 * asp); }
    pw &= ~1; ph &= ~1;
    if (pw != E_PW || ph != E_PH) { E_PW = pw; E_PH = ph; E_previewDirty = TRUE; if (E_eng) SetTimer(E_video, 1, 300, NULL); }
    SetRect(&E_propR, w - S(24) - propW, top, w - S(24), tlY - S(8));
    MoveWindow(E_props, E_propR.left, E_propR.top, propW, E_propR.bottom - E_propR.top, TRUE);
    LayoutProps();
    if (E_curOv >= 0) { E_curOv = -2; SyncOvl(FALSE); }
}
void EdPaint(HDC dc, int w, int h) {
    (void)w; (void)h;
    RECT bg = E_areaR; FillRectC(dc, &bg, RGB(24, 24, 24));
    wchar_t a[32], b[32], t[100]; FmtTC(playhead, a); FmtTC(TotalDur(), b);
    wsprintfW(t, L"%s  /  %s", a, b);
    RECT tr = { E_areaR.left, E_areaR.bottom - S(28), E_areaR.right, E_areaR.bottom - S(4) };
    SelectObject(dc, g_fNorm); SetTextColor(dc, C_WHITE); SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, t, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    double asp = ProjAspect(); wchar_t ar[48];
    if (T.aspect == 0) wsprintfW(ar, TR(L"Oran: otomatik")); else wsprintfW(ar, TR(L"Oran: %s"), T.aspect == 1 ? L"16:9" : T.aspect == 2 ? L"9:16" : T.aspect == 3 ? L"1:1" : T.aspect == 4 ? L"4:5" : L"21:9");
    (void)asp;
    RECT arr = { E_areaR.left + S(10), E_areaR.bottom - S(28), E_areaR.left + S(200), E_areaR.bottom - S(4) };
    SelectObject(dc, g_fTiny); SetTextColor(dc, C_GRAY); DrawTextW(dc, ar, -1, &arr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    if (!T.nv) FillRectC(dc, &E_videoR, C_BLACK);
    { RECT pr = E_propR; InflateRect(&pr, 1, 1); HBRUSH sb = CreateSolidBrush(C_SEP); FrameRect(dc, &pr, sb); DeleteObject(sb); }
}
void EdShow(BOOL show) {
    E_visible = show;
    int sw = show ? SW_SHOW : SW_HIDE;
    for (int i = 0; i < NBTN_E; i++) ShowWindow(E_b[i], sw);
    ShowWindow(E_tl, sw); ShowWindow(E_video, sw); ShowWindow(E_props, sw);
    if (show) {
        RECT cr; GetClientRect(g_hwnd, &cr); EdLayout(cr.right, cr.bottom);
        UpdateProps();
        EnsureMpv(); if (E_previewDirty) { RebuildPreview(); SeekTo(playhead); }
        if (TimelineEnd() > 0 && pxps == 40) FitZoom();
        for (int i = 0; i < nM; i++) Analyze(i);
    }
    else if (E_playing) PlayPause();
}
void EdShutdown(void) {
    if (E_playing) { E_playing = 0; KillTimer(g_hwnd, TIMER_ED); }
    if (E_exporting) StopTask(&E_expProc, &E_expCancel, FALSE);
    if (E_mus) { MpvDestroyH(E_mus); E_mus = NULL; }
    if (E_ovm) { MpvDestroyH(E_ovm); E_ovm = NULL; }
    if (E_mpv) { MpvDestroyH(E_mpv); E_mpv = NULL; }
    EngClose();
    AutoSave();
}
BOOL EdCommand(int id, int code, HWND ctl) {
    (void)code; (void)ctl;
    switch (id) {
    case ID_E_ADDV: OpenFiles(0); return TRUE;
    case ID_E_ADDM: OpenFiles(1); return TRUE;
    case ID_E_ADDT: AddText(); return TRUE;
    case ID_E_ADDO: OpenFiles(2); return TRUE;
    case ID_E_PLAY: PlayPause(); SetFocus(E_tl); return TRUE;
    case ID_E_SPLIT: Split(); SetFocus(E_tl); return TRUE;
    case ID_E_DEL: DeleteSel(); SetFocus(E_tl); return TRUE;
    case ID_E_UNDO: Undo(); SetFocus(E_tl); return TRUE;
    case ID_E_REDO: Redo(); SetFocus(E_tl); return TRUE;
    case ID_E_ZIN: pxps *= 1.5; if (pxps > 800) pxps = 800; InvalidateRect(E_tl, NULL, FALSE); return TRUE;
    case ID_E_ZOUT: pxps /= 1.5; if (pxps < 0.5) pxps = 0.5; InvalidateRect(E_tl, NULL, FALSE); return TRUE;
    case ID_E_SNAP: E_snap = !E_snap; BtnOn(E_b[11], E_snap); return TRUE;
    case ID_E_PROJ: ProjectMenu(); return TRUE;
    case ID_E_EXPORT: Export(); return TRUE;
    }
    return FALSE;
}
static double CurFps(void) { double loc; int i = ClipAt(playhead, &loc); double f = i >= 0 ? M[T.v[i].m].fps : 0; return f > 1 ? f : 30; }
BOOL EdHandleKey(MSG *msg) {
    if (!E_visible || msg->message != WM_KEYDOWN) return FALSE;
    wchar_t cls[16]; GetClassNameW(msg->hwnd, cls, 16);
    if (!lstrcmpiW(cls, L"Edit")) {
        if (msg->hwnd == PE_text) {
            if (msg->wParam == VK_RETURN && GetKeyState(VK_CONTROL) < 0) { ApplyEdit(PE_text); SetFocus(E_tl); return TRUE; }
            return FALSE;
        }
        if (GetParent(msg->hwnd) == E_props && msg->wParam == VK_RETURN) { ApplyEdit(msg->hwnd); SetFocus(E_tl); return TRUE; }
        return FALSE;
    }
    if (msg->hwnd != E_tl && msg->hwnd != g_hwnd && GetParent(msg->hwnd) != g_hwnd && GetParent(msg->hwnd) != E_props) return FALSE;
    BOOL ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    switch (msg->wParam) {
    case VK_SPACE: PlayPause(); return TRUE;
    case 'K': if (!ctrl) { if (E_playing) PlayPause(); return TRUE; } break;
    case 'L': if (!ctrl) { if (!E_playing) PlayPause(); return TRUE; } break;
    case 'J': if (!ctrl) { SeekTo(playhead - 1); return TRUE; } break;
    case 'S': if (ctrl) { SaveProjectAs(FALSE); return TRUE; } Split(); return TRUE;
    case 'T': if (!ctrl) { AddText(); return TRUE; } break;
    case 'M': if (!ctrl) { ToggleMarker(); return TRUE; } break;
    case 'Z': if (ctrl) { Undo(); return TRUE; } FitZoom(); return TRUE;
    case 'Y': if (ctrl) { Redo(); return TRUE; } break;
    case 'C': if (ctrl) { CopySel(); return TRUE; } break;
    case 'V': if (ctrl) { Paste(); return TRUE; } break;
    case 'D': if (ctrl) { Duplicate(); return TRUE; } break;
    case VK_DELETE: case VK_BACK: DeleteSel(); return TRUE;
    case VK_OEM_COMMA: if (E_playing) PlayPause(); SeekTo(playhead - 1.0 / CurFps()); return TRUE;
    case VK_OEM_PERIOD: if (E_playing) PlayPause(); SeekTo(playhead + 1.0 / CurFps() + 0.001); return TRUE;
    case VK_LEFT: SeekTo(playhead - (shift ? 5 : (ctrl ? 1.0 / CurFps() : 1))); return TRUE;
    case VK_RIGHT: SeekTo(playhead + (shift ? 5 : (ctrl ? 1.0 / CurFps() + 0.001 : 1))); return TRUE;
    case VK_HOME: SeekTo(0); return TRUE;
    case VK_END: SeekTo(TotalDur()); return TRUE;
    }
    return FALSE;
}
void EdEngineReady(void) {
    SaveSettingInt(L"EditorMotor", 1); E_engTried = 0;
    if (E_mpv) { MpvSetH(E_mpv, "pause", "yes"); }
    EngDecide();
    if (E_eng) { ShowWindow(E_ovw, SW_HIDE); E_previewDirty = TRUE; RebuildPreview(); SeekTo(playhead); }
}
void EdOnEditKill(HWND e) { if (GetParent(e) == E_props) ApplyEdit(e); }

// ---------- profesyonel editöre aktarma (Shotcut / MLT proje biçimi) ----------
// Aktarılanlar: video klipleri (kesimler, hız, ses seviyesi), müzik izi, katmanlar (konum, boyut, opaklık, yeşil ekran), yazılar.
// Renk efektleri, geçişler ve hareket (anahtar kare) Shotcut'ta yeniden ayarlanır.
static _Thread_local BOOL xmlFailed;
static void XmlEsc(FILE *f, const wchar_t *w) {
    char *u = ToUtf8(w); if (!u) { xmlFailed = TRUE; return; }
    for (char *p = u; p && *p; p++) {
        if (*p == '&') fputs("&amp;", f); else if (*p == '<') fputs("&lt;", f); else if (*p == '>') fputs("&gt;", f);
        else if (*p == '"') fputs("&quot;", f); else if (*p == '\r') ; else if (*p == '\n') fputs("&#10;", f); else fputc(*p, f);
    }
    free(u);
}
#include "mltw.c"
#include "altyazi.c"
// Proje menüsünden: zaman çizelgesini Shotcut projesi olarak kaydet ve profesyonel editörde aç
static void EdOpenInPro(void) {
    if (!T.nv && !T.no && !T.na) { ProOpen(NULL); return; }
    wchar_t dir[MAX_PATH], nm[MAX_PATH], out[MAX_PATH];
    PathJoin(dir, g_dirE, TR(L"Shotcut projeleri")); SHCreateDirectoryExW(NULL, dir, NULL);
    if (E_projFile[0]) { const wchar_t *s = wcsrchr(E_projFile, L'\\'); lstrcpynW(nm, s ? s + 1 : E_projFile, MAX_PATH - 8); wchar_t *d = wcsrchr(nm, L'.'); if (d) *d = 0; }
    else { SYSTEMTIME st; GetLocalTime(&st); wsprintfW(nm, TR(L"Proje %04d-%02d-%02d %02d.%02d"), st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute); }
    if (wcslen(dir) + wcslen(nm) + 6 > MAX_PATH) { Msg(NULL, TR(L"Proje dosyası yazılamadı."), MB_ICONWARNING); return; }
    wcscat(nm, L".mlt"); PathJoin(out, dir, nm);
    if (!WriteMltFull(out)) { Msg(NULL, TR(L"Proje dosyası yazılamadı."), MB_ICONWARNING); return; }
    ProOpen(out);
}
#ifdef VD_TEST
void EdTestMlt(const wchar_t *out) { WriteMltFull(out); }
#endif
