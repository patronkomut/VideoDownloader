// VideoDownloader - video bilgileri (süre, çözünürlük, FPS, kaynak) ve küçük resimler
// Bilgiler <kök>\.vd\meta.tsv dosyasında, küçük resimler <kök>\.vd\thumbs\<id>.bmp olarak tutulur.
#include "common.h"

static Meta **g_m = NULL;
static int g_nm = 0, g_capm = 0, g_nextId = 1;
static int *g_idx = NULL, g_idxCap = 0;      // açık adresleme tablosu (g_m indeksleri, -1 boş)
static CRITICAL_SECTION g_cs;
static HANDLE g_kick;
static BOOL g_loadFailed, g_readOnly;
static volatile LONG g_dirty = 0;
static wchar_t g_vdDir[MAX_PATH], g_thumbDir[MAX_PATH], g_dbPath[MAX_PATH];

void MetaLock(void) { EnterCriticalSection(&g_cs); }
void MetaUnlock(void) { LeaveCriticalSection(&g_cs); }

static unsigned HashPath(const wchar_t *p) {
    unsigned h = 2166136261u;
    for (; *p; p++) { wchar_t c = *p; if (c >= L'A' && c <= L'Z') c += 32; else if (c > 127) c = (wchar_t)(UINT_PTR)CharLowerW((LPWSTR)(UINT_PTR)c); h = (h ^ c) * 16777619u; }
    return h;
}
static void Reindex(void) {
    int cap = 64; while (cap < g_nm * 2 + 16) cap *= 2;
    free(g_idx); g_idx = (int *)malloc(sizeof(int) * cap); g_idxCap = cap;
    if (!g_idx) { g_idxCap = 0; return; }
    for (int i = 0; i < cap; i++) g_idx[i] = -1;
    for (int i = 0; i < g_nm; i++) {
        unsigned k = HashPath(g_m[i]->path) & (cap - 1);
        while (g_idx[k] >= 0) k = (k + 1) & (cap - 1);
        g_idx[k] = i;
    }
}
static int Find(const wchar_t *path) {
    if (!g_idxCap) {
        for (int i = 0; i < g_nm; i++) if (!lstrcmpiW(g_m[i]->path, path)) return i;
        return -1;
    }
    unsigned k = HashPath(path) & (g_idxCap - 1);
    while (g_idx[k] >= 0) { if (!lstrcmpiW(g_m[g_idx[k]]->path, path)) return g_idx[k]; k = (k + 1) & (g_idxCap - 1); }
    return -1;
}
static Meta *Add(const wchar_t *path) {
    if (g_nm == g_capm) {
        int cap = g_capm ? g_capm * 2 : 256;
        Meta **items = realloc(g_m, sizeof(*items) * cap);
        if (!items) return NULL;
        g_m = items; g_capm = cap;
    }
    Meta *m = (Meta *)calloc(1, sizeof(Meta));
    if (!m) return NULL;
    lstrcpynW(m->path, path, MAX_PATH);
    m->id = g_nextId++;
    g_m[g_nm++] = m;
    if (g_nm * 2 + 16 > g_idxCap) Reindex();
    else {
        unsigned k = HashPath(path) & (g_idxCap - 1);
        while (g_idx[k] >= 0) k = (k + 1) & (g_idxCap - 1);
        g_idx[k] = g_nm - 1;
    }
    return m;
}
static ULONGLONG FtToU(FILETIME f) { return ((ULONGLONG)f.dwHighDateTime << 32) | f.dwLowDateTime; }

// ---------- kaydet / yükle ----------
static char *Field(char **p) {
    char *s = *p, *t = strchr(s, '\t');
    if (t) { *t = 0; *p = t + 1; } else *p = s + strlen(s);
    return s;
}
// Çıkarılabilir ya da ağ sürücüsü takılı değilse dosya silinmiş sayılmaz: kaydı (kaynak, sıra, kapak) korunur.
static BOOL DriveGone(const wchar_t *path) {
    static wchar_t last; static BOOL gone;
    if (!path[0] || path[1] != L':') return FALSE;
    if (path[0] != last) { wchar_t root[4] = { path[0], L':', L'\\', 0 }; last = path[0]; gone = GetFileAttributesW(root) == INVALID_FILE_ATTRIBUTES; }
    return gone;
}
static void Load(void) {
    char *buf = ReadTextFile(g_dbPath, 256u << 20);
    if (!buf) { g_loadFailed = FileExists(g_dbPath); return; }
    char *line = buf;
    while (*line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        char *p = line;
        char *id = Field(&p), *path = Field(&p), *size = Field(&p), *mtime = Field(&p), *added = Field(&p),
             *dur = Field(&p), *w = Field(&p), *h = Field(&p), *fps = Field(&p), *vc = Field(&p), *pr = Field(&p),
             *url = Field(&p), *ch = Field(&p), *ord = Field(&p);
        if (*path) {
            wchar_t *wp = FromUtf8(path);
            if ((FileExists(wp) || DriveGone(wp)) && Find(wp) < 0) {
                Meta *m = Add(wp);
                if (!m) { free(wp); free(buf); g_loadFailed = TRUE; return; }
                m->id = atoi(id); if (m->id >= g_nextId) g_nextId = m->id + 1;
                m->size = _strtoui64(size, NULL, 10); m->mtime = _strtoui64(mtime, NULL, 10); m->added = _strtoui64(added, NULL, 10);
                m->dur = atof(dur); m->w = atoi(w); m->h = atoi(h); m->fps = atof(fps); m->probed = atoi(pr); if (m->probed == 2) m->probed = 0;
                wchar_t *t;
                t = FromUtf8(vc); lstrcpynW(m->vcodec, t, 24); free(t);
                t = FromUtf8(url); lstrcpynW(m->url, t, 512); free(t);
                t = FromUtf8(ch); lstrcpynW(m->channel, t, 128); free(t);
                m->order = atoi(ord);
            }
            free(wp);
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(buf);
}
void MetaSaveNow(void) {
    if (g_readOnly || g_loadFailed || !InterlockedExchange(&g_dirty, 0)) return;
    MetaLock();
    wchar_t tmp[MAX_PATH];
    BOOL ok = GetTempFileNameW(g_vdDir, L"vdm", 0, tmp) != 0;
    if (ok) {
        HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) { DeleteFileW(tmp); ok = FALSE; }
        for (int i = 0; ok && i < g_nm; i++) {
            Meta *m = g_m[i];
            if (!m->path[0]) continue;
            char *p = ToUtf8(m->path), *vc = ToUtf8(m->vcodec), *u = ToUtf8(m->url), *c = ToUtf8(m->channel);
            if (!p || !vc || !u || !c) ok = FALSE;
            else {
                for (char *q = c; *q; q++) if (*q == '\t' || *q == '\n' || *q == '\r') *q = ' ';
                char line[8192];
                int n = snprintf(line, sizeof(line), "%d\t%s\t%llu\t%llu\t%llu\t%.3f\t%d\t%d\t%.3f\t%s\t%d\t%s\t%s\t%d\n",
                    m->id, p, m->size, m->mtime, m->added, m->dur, m->w, m->h, m->fps, vc, m->probed, u, c, m->order);
                ok = n > 0 && n < (int)sizeof(line) && WriteBytes(f, line, n);
            }
            free(p); free(vc); free(u); free(c);
        }
        ok = CommitFile(f, tmp, g_dbPath, ok);
    }
    if (!ok) MetaSaveSoon();
    MetaUnlock();
}
void MetaSaveSoon(void) { InterlockedExchange(&g_dirty, 1); }

// ---------- arka plan: bilgileri ve küçük resimleri üret ----------
static void Probe(const wchar_t *path, int id, Meta *out) {
    static wchar_t cmd[MAX_PATH * 3];
    wsprintfW(cmd, L"\"%s\\ffprobe.exe\" -v error -select_streams v:0 -show_entries stream=codec_name,width,height,avg_frame_rate:stream_side_data=rotation:format=duration -of default=nw=1 \"%s\"",
              g_tools, path);
    char *o = RunCapture(cmd, g_tools, 20000);
    out->probed = -1;
    if (o) {
        BOOL turned = RotatedQuarter(o);
        char *line = o;
        while (*line) {
            char *nl = strchr(line, '\n'); if (nl) *nl = 0;
            size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
            if (!strncmp(line, "duration=", 9)) { out->dur = atof(line + 9); out->probed = 1; }
            else if (!strncmp(line, "width=", 6)) out->w = atoi(line + 6);
            else if (!strncmp(line, "height=", 7)) out->h = atoi(line + 7);
            else if (!strncmp(line, "codec_name=", 11)) { wchar_t *t = FromUtf8(line + 11); lstrcpynW(out->vcodec, t, 24); free(t); }
            else if (!strncmp(line, "avg_frame_rate=", 15)) { int a = 0, b = 1; sscanf(line + 15, "%d/%d", &a, &b); if (b) out->fps = (double)a / b; }
            if (!nl) break;
            line = nl + 1;
        }
        free(o);
        if (turned) { int t = out->w; out->w = out->h; out->h = t; }
    }
    if (out->w > 0 && !IsAudioExt(path)) {
        wchar_t bmp[MAX_PATH]; wchar_t nm[32]; wsprintfW(nm, L"%d.bmp", id);
        PathJoin(bmp, g_thumbDir, nm);
        double t = out->dur > 0 ? out->dur * 0.1 : 1; if (t > 30) t = 30;
        char ts[32]; snprintf(ts, sizeof(ts), "%.2f", t);
        wchar_t wts[32]; MultiByteToWideChar(CP_UTF8, 0, ts, -1, wts, 32);
        wsprintfW(cmd, L"\"%s\\ffmpeg.exe\" -v error -y -ss %s -i \"%s\" -frames:v 1 "
                       L"-vf \"scale=256:144:force_original_aspect_ratio=decrease,pad=256:144:(ow-iw)/2:(oh-ih)/2:black\" -pix_fmt bgr24 \"%s\"",
                  g_tools, wts, path, bmp);
        RunHidden(cmd, g_tools, 30000);
    }
}
static DWORD WINAPI Worker(LPVOID p) {
    (void)p;
    VdBackgroundThread(BELOW_NORMAL_PRIORITY_CLASS);
    DWORD lastPost = 0;
    for (;;) {
        WaitForSingleObject(g_kick, 3000);
        for (;;) {
            if (!g_ready) break;
            wchar_t path[MAX_PATH]; int id = 0, found = 0;
            MetaLock();
            for (int i = 0; i < g_nm; i++) if (g_m[i]->probed == 0) { lstrcpynW(path, g_m[i]->path, MAX_PATH); id = g_m[i]->id; found = 1; g_m[i]->probed = 2; break; }
            MetaUnlock();
            if (!found) break;
            Meta r; memset(&r, 0, sizeof(r));
            Probe(path, id, &r);
            MetaLock();
            int k = Find(path);
            if (k >= 0 && g_m[k]->id == id && g_m[k]->probed == 2) {   // 2 değilse inceleme sırasında dosya değişti: yeniden incelenecek
                Meta *m = g_m[k];
                m->dur = r.dur; m->w = r.w; m->h = r.h; m->fps = r.fps; m->probed = r.probed;
                lstrcpynW(m->vcodec, r.vcodec, 24);
                if (r.probed < 0 && !FileExists(path)) m->size = 0;   // sürücü geri takılınca yeniden incelensin
                if (m->hbm) { DeleteObject(m->hbm); m->hbm = NULL; }
            }
            MetaUnlock();
            MetaSaveSoon();
            if (GetTickCount() - lastPost > 400) { PostMessageW(g_hwnd, WM_APP_META, 0, 0); lastPost = GetTickCount(); }
        }
        PostMessageW(g_hwnd, WM_APP_META, 0, 0);
        MetaSaveNow();
    }
    return 0;
}
void MetaKick(void) { SetEvent(g_kick); }

static void MetaPaths(void) {
    InitializeCriticalSection(&g_cs);
    PathJoin(g_vdDir, g_root, L".vd");
    PathJoin(g_thumbDir, g_vdDir, L"thumbs");
    PathJoin(g_dbPath, g_vdDir, L"meta.tsv");
}
static FILETIME g_readTime;
static FILETIME DbTime(void) { WIN32_FILE_ATTRIBUTE_DATA fa = { 0 }; GetFileAttributesExW(g_dbPath, GetFileExInfoStandard, &fa); return fa.ftLastWriteTime; }
void MetaInitReadOnly(void) {
    MetaPaths();
    g_readOnly = TRUE;
    Reindex();
    g_readTime = DbTime();
    Load();
}
BOOL MetaReload(void) {
    FILETIME now = DbTime();
    if (!g_readOnly || !CompareFileTime(&now, &g_readTime)) return FALSE;
    MetaLock();
    for (int i = 0; i < g_nm; i++) { if (g_m[i]->hbm) DeleteObject(g_m[i]->hbm); free(g_m[i]); }
    g_nm = 0; g_nextId = 1;
    Reindex();
    g_readTime = now;
    Load();
    MetaUnlock();
    return TRUE;
}
void MetaInit(void) {
    MetaPaths();
    SHCreateDirectoryExW(NULL, g_thumbDir, NULL);
    SetFileAttributesW(g_vdDir, FILE_ATTRIBUTE_HIDDEN);
    Reindex();
    Load();
    g_kick = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE worker = g_kick ? CreateThread(NULL, 0, Worker, NULL, 0, NULL) : NULL;
    if (worker) CloseHandle(worker);
}

// dosyanın kaydını getir; yoksa (create) oluştur. Dosya değiştiyse yeniden incelenmek üzere işaretler.
static void CustomThumbPath(int id, wchar_t *out);
Meta *MetaGet(const wchar_t *path, BOOL create) {
    MetaLock();
    int k = Find(path);
    Meta *m = k >= 0 ? g_m[k] : NULL;
    if (create) {
        WIN32_FILE_ATTRIBUTE_DATA fa;
        if (GetFileAttributesExW(path, GetFileExInfoStandard, &fa)) {
            ULONGLONG size = ((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow, mt = FtToU(fa.ftLastWriteTime);
            if (!m) {
                m = Add(path);
                if (!m) { MetaUnlock(); return NULL; }
                // Artık kitaplıkta olmayan bir dosyanın özel resmini yeni videoya verme.
                wchar_t custom[MAX_PATH];
                CustomThumbPath(m->id, custom);
                while (FileExists(custom)) {
                    m->id = g_nextId++;
                    CustomThumbPath(m->id, custom);
                }
                m->added = FtToU(fa.ftCreationTime);
                if (mt > m->added) m->added = mt;
                m->size = size; m->mtime = mt;
                MetaSaveSoon(); SetEvent(g_kick);
            } else if (m->size != size || m->mtime != mt) {
                m->size = size; m->mtime = mt;
                m->probed = 0;
                MetaSaveSoon(); SetEvent(g_kick);
            }
        }
    }
    MetaUnlock();
    return m;
}
void MetaMoved(const wchar_t *from, const wchar_t *to) {
    MetaLock();
    int k = Find(from);
    if (k >= 0) {
        Meta *m = g_m[k];
        int old = Find(to);
        if (old >= 0 && old != k) {
            // Hedefte daha önce silinen dosyanın küçük resmini ve kaynağını kullanma.
            g_m[old]->path[0] = 0;
            g_m[old]->probed = -1;
        }
        lstrcpynW(m->path, to, MAX_PATH);
        if (m->probed == 2) { m->probed = 0; MetaKick(); }
        Reindex(); MetaSaveSoon();
    }
    MetaUnlock();
}
void MetaReprobe(const wchar_t *path) {   // dosya içeriği değişti (ör. küçültüldü): bilgileri ve küçük resmi yeniden üret
    MetaLock();
    int k = Find(path);
    if (k >= 0) { g_m[k]->probed = 0; MetaSaveSoon(); }
    MetaUnlock();
    MetaKick();
}
void MetaSetSource(const wchar_t *path, const wchar_t *url, const wchar_t *channel) {
    Meta *m = MetaGet(path, TRUE);
    if (!m) return;
    MetaLock();
    if (url && *url) lstrcpynW(m->url, url, 512);
    if (channel && *channel && wcscmp(channel, L"NA")) lstrcpynW(m->channel, channel, 128);
    MetaUnlock();
    MetaSaveSoon();
}
void MetaSetOrder(const wchar_t *path, int order) {
    Meta *m = MetaGet(path, TRUE);
    if (!m) return;
    MetaLock(); if (m->order != order) { m->order = order; MetaSaveSoon(); } MetaUnlock();
}
// kullanıcının seçtiği küçük resim thumbs\c<id>.bmp olarak durur; yeniden incelemede üzerine yazılmaz
static void CustomThumbPath(int id, wchar_t *out) {
    wchar_t nm[32]; wsprintfW(nm, L"c%d.bmp", id);
    if (wcslen(g_thumbDir) + wcslen(nm) + 2 > MAX_PATH) { out[0] = 0; return; }
    PathJoin(out, g_thumbDir, nm);
}
HBITMAP MetaThumb(Meta *m) {
    if (!m) return NULL;
    if (m->hbm) return m->hbm;
    wchar_t bmp[MAX_PATH], nm[32];
    CustomThumbPath(m->id, bmp);
    if (!FileExists(bmp)) {
        if (m->probed != 1) return NULL;
        wsprintfW(nm, L"%d.bmp", m->id);
        PathJoin(bmp, g_thumbDir, nm);
    }
    if (!FileExists(bmp)) return NULL;
    m->hbm = (HBITMAP)LoadImageW(NULL, bmp, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
    return m->hbm;
}
// yt-dlp'nin indirme sonrası yazdığı "yol<TAB>bağlantı<TAB>kanal" satırlarını içe al
int MetaImportNew(const wchar_t *tsvPath) {
    int cnt = 0;
    char *buf = ReadTextFile(tsvPath, 64u << 20);
    if (!buf) return 0;
    DeleteFileW(tsvPath);
    char *line = buf;
    while (*line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        char *p = line;
        char *path = Field(&p), *url = Field(&p), *ch = Field(&p);
        if (*path) {
            wchar_t *wp = FromUtf8(path), *wu = FromUtf8(url), *wc = FromUtf8(ch);
            if (FileExists(wp)) { MetaSetSource(wp, wu, wc); cnt++; }
            free(wp); free(wu); free(wc);
        }
        if (!nl) break;
        line = nl + 1;
    }
    free(buf);
    return cnt;
}

// ---------- küçük resmi değiştirme ----------
// Kaynaktan (resim dosyası ya da videonun bir anı) 256x144 BMP üretir. Başarılıysa TRUE.
BOOL MetaMakeThumb(const wchar_t *src, double at, const wchar_t *out) {
    static wchar_t cmd[MAX_PATH * 3 + 400];
    wchar_t dir[MAX_PATH], tmp[MAX_PATH];
    lstrcpynW(dir, out, MAX_PATH);
    wchar_t *bs = wcsrchr(dir, L'\\'); if (!bs) return FALSE;
    *bs = 0;
    if (!GetTempFileNameW(dir, L"vdt", 0, tmp)) return FALSE;
    wchar_t ss[48] = L"";
    if (at >= 0) { char t[32]; snprintf(t, sizeof t, "%.2f", at); wchar_t w[32]; MultiByteToWideChar(CP_UTF8, 0, t, -1, w, 32); _snwprintf(ss, 47, L"-ss %s ", w); }
    _snwprintf(cmd, ARRAYSIZE(cmd) - 1, L"\"%s\\ffmpeg.exe\" -v error -y %s-i \"%s\" -frames:v 1 "
               L"-vf \"scale=256:144:force_original_aspect_ratio=decrease,pad=256:144:(ow-iw)/2:(oh-ih)/2:black\" -pix_fmt bgr24 -c:v bmp -f image2 -update 1 \"%s\"",
               g_tools, ss, src, tmp);
    cmd[ARRAYSIZE(cmd) - 1] = 0;
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (RunHidden(cmd, g_tools, 30000) != 0 || !GetFileAttributesExW(tmp, GetFileExInfoStandard, &fa) || fa.nFileSizeLow < 1000) { DeleteFileW(tmp); return FALSE; }
    if (!MoveFileExW(tmp, out, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(tmp); return FALSE; }
    return TRUE;
}
static void DropBitmap(const wchar_t *path) {
    MetaLock();
    int k = Find(path);
    if (k >= 0 && g_m[k]->hbm) { DeleteObject(g_m[k]->hbm); g_m[k]->hbm = NULL; }
    MetaUnlock();
}
// image: resim dosyası (at < 0) ya da videonun kendisi (at saniyesindeki kare)
BOOL MetaSetThumb(const wchar_t *path, const wchar_t *image, double at) {
    Meta *m = MetaGet(path, TRUE);
    if (!m) return FALSE;
    wchar_t out[MAX_PATH]; CustomThumbPath(m->id, out);
    if (!MetaMakeThumb(image ? image : path, image ? -1 : at, out)) return FALSE;
    DropBitmap(path);
    return TRUE;
}
BOOL MetaHasCustomThumb(const wchar_t *path) {
    Meta *m = MetaGet(path, FALSE);
    if (!m) return FALSE;
    wchar_t out[MAX_PATH]; CustomThumbPath(m->id, out);
    return FileExists(out);
}
BOOL MetaResetThumb(const wchar_t *path) {
    Meta *m = MetaGet(path, FALSE);
    if (!m) return FALSE;
    wchar_t out[MAX_PATH]; CustomThumbPath(m->id, out);
    if (!DeleteFileW(out) && GetLastError() != ERROR_FILE_NOT_FOUND) return FALSE;
    DropBitmap(path);
    return TRUE;
}
// şu an gösterilen küçük resmin dosyası (özel ya da otomatik)
BOOL MetaThumbFile(const wchar_t *path, wchar_t *out) {
    Meta *m = MetaGet(path, FALSE);
    if (!m) return FALSE;
    CustomThumbPath(m->id, out);
    if (FileExists(out)) return TRUE;
    wchar_t nm[32]; wsprintfW(nm, L"%d.bmp", m->id); PathJoin(out, g_thumbDir, nm);
    return FileExists(out);
}
