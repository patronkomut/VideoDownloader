// VideoDownloader - video bilgileri (süre, çözünürlük, FPS, kaynak) ve küçük resimler
// Bilgiler <kök>\.vd\meta.tsv dosyasında, küçük resimler <kök>\.vd\thumbs\<id>.bmp olarak tutulur.
#include "common.h"

static Meta **g_m = NULL;
static int g_nm = 0, g_capm = 0, g_nextId = 1;
static int *g_idx = NULL, g_idxCap = 0;      // açık adresleme tablosu (g_m indeksleri, -1 boş)
static CRITICAL_SECTION g_cs;
static HANDLE g_kick;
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
    for (int i = 0; i < cap; i++) g_idx[i] = -1;
    for (int i = 0; i < g_nm; i++) {
        unsigned k = HashPath(g_m[i]->path) & (cap - 1);
        while (g_idx[k] >= 0) k = (k + 1) & (cap - 1);
        g_idx[k] = i;
    }
}
static int Find(const wchar_t *path) {
    if (!g_idxCap) return -1;
    unsigned k = HashPath(path) & (g_idxCap - 1);
    while (g_idx[k] >= 0) { if (!lstrcmpiW(g_m[g_idx[k]]->path, path)) return g_idx[k]; k = (k + 1) & (g_idxCap - 1); }
    return -1;
}
static Meta *Add(const wchar_t *path) {
    if (g_nm == g_capm) { g_capm = g_capm ? g_capm * 2 : 256; g_m = (Meta **)realloc(g_m, sizeof(Meta *) * g_capm); }
    Meta *m = (Meta *)calloc(1, sizeof(Meta));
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
static void Load(void) {
    HANDLE f = CreateFileW(g_dbPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER sz; GetFileSizeEx(f, &sz);
    char *buf = (char *)malloc((size_t)sz.QuadPart + 1); DWORD rd = 0;
    ReadFile(f, buf, (DWORD)sz.QuadPart, &rd, NULL); buf[rd] = 0;
    CloseHandle(f);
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
            if (FileExists(wp) && Find(wp) < 0) {
                Meta *m = Add(wp);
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
    if (!InterlockedExchange(&g_dirty, 0)) return;
    wchar_t tmp[MAX_PATH]; wsprintfW(tmp, L"%s.tmp", g_dbPath);
    MetaLock();
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) {
        for (int i = 0; i < g_nm; i++) {
            Meta *m = g_m[i];
            char *p = ToUtf8(m->path), *vc = ToUtf8(m->vcodec), *u = ToUtf8(m->url), *c = ToUtf8(m->channel);
            for (char *q = c; *q; q++) if (*q == '\t' || *q == '\n' || *q == '\r') *q = ' ';
            size_t n = strlen(p) + strlen(u) + strlen(c) + 256;
            char *line = (char *)malloc(n);
            int len = snprintf(line, n, "%d\t%s\t%llu\t%llu\t%llu\t%.3f\t%d\t%d\t%.3f\t%s\t%d\t%s\t%s\t%d\n",
                               m->id, p, m->size, m->mtime, m->added, m->dur, m->w, m->h, m->fps, vc, m->probed, u, c, m->order);
            DWORD wr; WriteFile(f, line, (DWORD)len, &wr, NULL);
            free(line); free(p); free(vc); free(u); free(c);
        }
        CloseHandle(f);
        MoveFileExW(tmp, g_dbPath, MOVEFILE_REPLACE_EXISTING);
    }
    MetaUnlock();
}
void MetaSaveSoon(void) { InterlockedExchange(&g_dirty, 1); }

// ---------- arka plan: bilgileri ve küçük resimleri üret ----------
static void Probe(const wchar_t *path, int id, Meta *out) {
    static wchar_t cmd[MAX_PATH * 3];
    wsprintfW(cmd, L"\"%s\\ffprobe.exe\" -v error -select_streams v:0 -show_entries stream=codec_name,width,height,avg_frame_rate:format=duration -of default=nw=1 \"%s\"",
              g_tools, path);
    char *o = RunCapture(cmd, g_tools, 20000);
    out->probed = -1;
    if (o) {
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
            if (k >= 0) {
                Meta *m = g_m[k];
                m->dur = r.dur; m->w = r.w; m->h = r.h; m->fps = r.fps; m->probed = r.probed;
                lstrcpynW(m->vcodec, r.vcodec, 24);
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

void MetaInit(void) {
    InitializeCriticalSection(&g_cs);
    PathJoin(g_vdDir, g_root, L".vd");
    PathJoin(g_thumbDir, g_vdDir, L"thumbs");
    PathJoin(g_dbPath, g_vdDir, L"meta.tsv");
    SHCreateDirectoryExW(NULL, g_thumbDir, NULL);
    SetFileAttributesW(g_vdDir, FILE_ATTRIBUTE_HIDDEN);
    Reindex();
    Load();
    g_kick = CreateEventW(NULL, FALSE, FALSE, NULL);
    CloseHandle(CreateThread(NULL, 0, Worker, NULL, 0, NULL));
}

// dosyanın kaydını getir; yoksa (create) oluştur. Dosya değiştiyse yeniden incelenmek üzere işaretler.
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
                m->added = FtToU(fa.ftCreationTime);
                if (mt > m->added) m->added = mt;
                m->size = size; m->mtime = mt;
                MetaSaveSoon(); SetEvent(g_kick);
            } else if (m->size != size || m->mtime != mt) {
                m->size = size; m->mtime = mt;
                if (m->probed != 2) m->probed = 0;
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
    if (k >= 0) { lstrcpynW(g_m[k]->path, to, MAX_PATH); Reindex(); MetaSaveSoon(); }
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
HBITMAP MetaThumb(Meta *m) {
    if (!m || m->probed != 1) return NULL;
    if (m->hbm) return m->hbm;
    wchar_t bmp[MAX_PATH], nm[32]; wsprintfW(nm, L"%d.bmp", m->id);
    PathJoin(bmp, g_thumbDir, nm);
    if (!FileExists(bmp)) return NULL;
    m->hbm = (HBITMAP)LoadImageW(NULL, bmp, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
    return m->hbm;
}
// yt-dlp'nin indirme sonrası yazdığı "yol<TAB>bağlantı<TAB>kanal" satırlarını içe al
int MetaImportNew(const wchar_t *tsvPath) {
    int cnt = 0;
    HANDLE f = CreateFileW(tsvPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER sz; GetFileSizeEx(f, &sz);
    char *buf = (char *)malloc((size_t)sz.QuadPart + 1); DWORD rd = 0;
    ReadFile(f, buf, (DWORD)sz.QuadPart, &rd, NULL); buf[rd] = 0;
    CloseHandle(f);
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
