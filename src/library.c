// VideoDownloader - kitaplık (4K Video Downloader+ benzeri liste)
#include "common.h"
#include "ui.h"
#include <commdlg.h>
static void CoverPath(const wchar_t *dir, wchar_t *out);

enum { T_ALL = 0, T_VID, T_AUD, T_PL, T_REC, T_ED, T_COUNT };
enum { ID_F0 = 400, ID_SEARCH = 410, ID_SORT, ID_NEWPL, ID_RECDIR, ID_OPENDIR, ID_BACK, ID_PLAYALL, ID_LIST, ID_PICKFILE };
enum { M_UPS_FAST = 96, M_UPS_BEST = 95, M_UPS_STOP = 94, M_PRO = 93, M_SHARE = 92, M_SHRINK = 91, M_EDIT = 90, M_PLAYTAB = 89, M_PLAY = 1, M_PLAYSEL, M_DETAILS, M_SHOW, M_OPENDIR2, M_COPYURL, M_OPENURL, M_DELETE, M_RENAME, M_NEWLIST, M_ENTER,
       M_SORT0 = 50, M_UP = 60, M_DOWN, M_TOP, M_BOTTOM, M_RENFILE, M_THUMB_IMG, M_THUMB_FRAME, M_THUMB_RESET,
       M_COVER_IMG, M_COVER_RESET, M_COVER_FROM, M_DL_HERE, M_MOVE_BASE = 1000 };

typedef struct {
    wchar_t path[MAX_PATH], name[MAX_PATH], first[MAX_PATH];
    int isPl, count, w, h; ULONGLONG size, added; double dur, fps;
    wchar_t vcodec[24], channel[128], url[512];
    int order, ext;
    int man;            // elle verilen sıra (0: yok)
    HBITMAP cover;      // oynatma listesinin özel kapağı (.kapak.bmp)
} Ent;
typedef struct { int type; int idx; } Row;   // type 0: indirme işi, 1: öğe

static Ent *E = NULL; static int nE = 0, capE = 0;
static Row *R = NULL; static int nR = 0, capR = 0;
static int L_tab = T_ALL, L_sort = 0, L_inPl = 0;
static wchar_t L_plPath[MAX_PATH], L_plName[MAX_PATH], L_search[256];
static HWND L_f[T_COUNT], L_searchEd, L_sortBtn, L_newPl, L_recDir, L_openDir, L_back, L_playAll, L_lb;
static HWND L_pickFile;
static BOOL L_embed = FALSE;   // kitaplık oynatıcının içindeki sekmede: yalnızca seçip oynatmak için (dosyaları ana program yönetir)
#define L_Y(n) (S(n) - (L_embed ? S(118) : 0))   // sekmede üstteki başlık ve indirme çubuğu yok
static WNDPROC L_oldProc;
static RECT L_area;
static int L_w = 0;
static ULONGLONG L_totSize; static double L_totDur;
static const wchar_t *TABNAMES[T_COUNT] = { L"Tümü", L"Video", L"Ses", L"Oynatma listeleri", L"Kayıtlar", L"Düzenlenenler" };
#define NSORT 5
#define SORT_MAN 4
static const wchar_t *SORTNAMES[NSORT] = { L"Eklenme tarihi", L"Ad", L"Boyut", L"Süre", L"Elle (sürükle-bırak)" };
static BOOL L_dragging = FALSE; static int L_dropRow = -1, L_dropOn = -1;
#define ROW_H S(72)

// ---------- veri toplama ----------
static Ent *NewEnt(void) {
    if (nE == capE) {
        int cap = capE ? capE * 2 : 128;
        Ent *entries = realloc(E, sizeof(Ent) * cap);
        if (!entries) return NULL;
        E = entries; capE = cap;
    }
    Ent *e = &E[nE++]; memset(e, 0, sizeof(Ent)); return e;
}
static void FillFromMeta(Ent *e) {
    Meta *m = MetaGet(e->path, TRUE);
    if (!m) return;
    MetaLock();
    e->size = m->size; e->added = m->added; e->dur = m->dur; e->w = m->w; e->h = m->h; e->fps = m->fps;
    lstrcpynW(e->vcodec, m->vcodec, 24); lstrcpynW(e->channel, m->channel, 128); lstrcpynW(e->url, m->url, 512);
    e->order = m->order;
    MetaUnlock();
}
// filter: 0 her medya, 1 sadece video, 2 sadece ses
static int ScanDir(const wchar_t *dir, int filter, BOOL add, ULONGLONG *size, double *dur, wchar_t *first, ULONGLONG *newest) {
    wchar_t pat[MAX_PATH], full[MAX_PATH];
    PathJoin(pat, dir, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int c = 0;
    do {
        if (fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN) || fd.cFileName[0] == L'.') continue;
        if (filter == 1 ? !IsVideoExt(fd.cFileName) : filter == 2 ? !IsAudioExt(fd.cFileName) : !IsMediaExt(fd.cFileName)) continue;
        if (wcslen(dir) + wcslen(fd.cFileName) + 2 > MAX_PATH) continue;
        PathJoin(full, dir, fd.cFileName);
        if (add) {
            Ent *e = NewEnt(); if (!e) break;
            lstrcpynW(e->path, full, MAX_PATH);
            lstrcpynW(e->name, fd.cFileName, MAX_PATH);
            wchar_t *dot = wcsrchr(e->name, L'.'); if (dot) *dot = 0;
            FillFromMeta(e);
        } else {
            Meta *m = MetaGet(full, TRUE);
            if (m) {
                MetaLock();
                if (size) *size += m->size;
                if (dur) *dur += m->dur;
                if (newest && m->added > *newest) *newest = m->added;
                MetaUnlock();
            }
            if (first && (!first[0] || lstrcmpiW(full, first) < 0)) lstrcpynW(first, full, MAX_PATH);
        }
        c++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return c;
}
static void ScanPlaylistsIn(const wchar_t *root, int ext) {
    wchar_t pat[MAX_PATH], full[MAX_PATH];
    PathJoin(pat, root, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
        if (wcslen(root) + wcslen(fd.cFileName) + 2 > MAX_PATH) continue;
        PathJoin(full, root, fd.cFileName);
        Ent *e = NewEnt(); if (!e) break;
        e->isPl = 1; e->ext = ext;
        lstrcpynW(e->path, full, MAX_PATH);
        if (!ext || !ExtPlaylistTitle(full, e->name, MAX_PATH)) lstrcpynW(e->name, fd.cFileName, MAX_PATH);
        e->added = ((ULONGLONG)fd.ftCreationTime.dwHighDateTime << 32) | fd.ftCreationTime.dwLowDateTime;
        int idx = (int)(e - E);
        ULONGLONG sz = 0, newest = e->added; double du = 0; wchar_t first[MAX_PATH] = L"";
        int c = ScanDir(full, 0, FALSE, &sz, &du, first, &newest);
        e = &E[idx];   // realloc olmuş olabilir
        if (!c && ext) { nE--; continue; }   // 4K Video Downloader+'ın boş klasörlerini gösterme
        e->count = c; e->size = sz; e->dur = du; e->added = newest;
        lstrcpynW(e->first, first, MAX_PATH);
        { wchar_t cv[MAX_PATH]; CoverPath(full, cv); if (FileExists(cv)) e->cover = (HBITMAP)LoadImageW(NULL, cv, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION); }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}
static void ScanPlaylists(void) {
    ScanPlaylistsIn(g_dirP, 0);
    for (int i = 0; i < ExtRootCount(); i++) ScanPlaylistsIn(ExtRoot(i), 1);
}
static void ScanExtSingles(int filter) { for (int i = 0; i < ExtRootCount(); i++) { int s = nE; ScanDir(ExtRoot(i), filter, TRUE, NULL, NULL, NULL, NULL); for (int k = s; k < nE; k++) E[k].ext = 1; } }
static void Lower(const wchar_t *in, wchar_t *out, int cap) { lstrcpynW(out, in, cap); CharLowerBuffW(out, (DWORD)wcslen(out)); }
static void CurView(wchar_t *v) { if (L_inPl) lstrcpyW(v, L"P"); else wsprintfW(v, L"T%d", L_tab); }
static int L_cmpInPl = 0;
static int CmpEnt(const void *a, const void *b);
static int CmpName(const void *a, const void *b);
static int CmpMan(const void *a, const void *b) {
    const Ent *x = (const Ent *)a, *y = (const Ent *)b;
    if (x->man > 0 && y->man > 0 && x->man != y->man) return x->man - y->man;
    if ((x->man > 0) != (y->man > 0)) return (x->man > 0) == (L_cmpInPl != 0) ? -1 : 1;   // liste içinde sırasızlar sona, sekmelerde başa
    if (x->isPl != y->isPl) return y->isPl - x->isPl;
    if (L_cmpInPl) return CmpName(a, b);
    if (x->added != y->added) return x->added < y->added ? 1 : -1;
    return lstrcmpiW(x->name, y->name);
}
static void FreeCovers(void) { for (int i = 0; i < nE; i++) if (E[i].cover) { DeleteObject(E[i].cover); E[i].cover = NULL; } }
static void CoverPath(const wchar_t *dir, wchar_t *out) {
    if (wcslen(dir) + wcslen(L"\\.kapak.bmp") >= MAX_PATH) { out[0] = 0; return; }
    PathJoin(out, dir, L".kapak.bmp");
}
static int CmpEnt(const void *a, const void *b) {
    const Ent *x = (const Ent *)a, *y = (const Ent *)b;
    if (x->isPl != y->isPl) return y->isPl - x->isPl;
    switch (L_sort) {
    case 1: return lstrcmpiW(x->name, y->name);
    case 2: return x->size < y->size ? 1 : x->size > y->size ? -1 : 0;
    case 3: return x->dur < y->dur ? 1 : x->dur > y->dur ? -1 : 0;
    default:
        if (x->added != y->added) return x->added < y->added ? 1 : -1;
        return lstrcmpiW(x->name, y->name);
    }
}
static int CmpName(const void *a, const void *b) {
    const Ent *x = (const Ent *)a, *y = (const Ent *)b;
    if (x->order > 0 && y->order > 0 && x->order != y->order) return x->order - y->order;   // oynatma listesi sırası
    if ((x->order > 0) != (y->order > 0)) return x->order > 0 ? -1 : 1;
    return lstrcmpiW(x->name, y->name);
}

static void UpdateHeaderCtls(void);
static RECT L_searchBox; static int L_recX = 0, L_backW = 0;
BOOL LibOpenPlaylist(wchar_t *out) {
    if (L_embed || !L_inPl) return FALSE;
    lstrcpynW(out, L_plPath, MAX_PATH);
    return TRUE;
}
static void BuildRows(void) {
    nR = 0;
    BOOL showJobs = L_inPl || (L_tab == T_ALL || L_tab == T_VID || L_tab == T_AUD || L_tab == T_PL);
    int need = nE + g_njobs + 1;
    if (need > capR) {
        Row *rows = realloc(R, sizeof(Row) * (need + 64));
        if (!rows) { L_totSize = 0; L_totDur = 0; return; }
        R = rows; capR = need + 64;
    }
    if (showJobs) for (int i = 0; i < g_njobs; i++) if (!L_inPl || !lstrcmpiW(g_jobs[i]->dest, L_plPath)) { R[nR].type = 0; R[nR].idx = i; nR++; }
    wchar_t q[256], nm[MAX_PATH];
    Lower(L_search, q, 256);
    L_totSize = 0; L_totDur = 0;
    for (int i = 0; i < nE; i++) {
        if (q[0]) { Lower(E[i].name, nm, MAX_PATH); if (!wcsstr(nm, q)) continue; }
        R[nR].type = 1; R[nR].idx = i; nR++;
        L_totSize += E[i].size; L_totDur += E[i].dur;
    }
}
static void FillLB(void) {
    int top = (int)SendMessageW(L_lb, LB_GETTOPINDEX, 0, 0);
    SendMessageW(L_lb, WM_SETREDRAW, FALSE, 0);
    SendMessageW(L_lb, LB_RESETCONTENT, 0, 0);
    int n = nR ? nR : 1;
    for (int i = 0; i < n; i++) SendMessageW(L_lb, LB_ADDSTRING, 0, (LPARAM)L"");
    if (top > 0 && top < n) SendMessageW(L_lb, LB_SETTOPINDEX, top, 0);
    SendMessageW(L_lb, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(L_lb, NULL, FALSE);
}
// ---------- klasör izleyici: kitaplık yalnızca bir şey değiştiğinde yeniden taranır ----------
static volatile LONG L_dirty = 0;
static HANDLE L_watchKick = NULL;
BOOL LibIsDirty(void) { return L_dirty != 0; }
// Klasör değişikliklerini ReadDirectoryChangesW ile izler. Programın kendi bilgi klasörü (.vd: meta.tsv,
// küçük resimler) ve yarım indirme parçaları yok sayılır; yoksa her kayıt yeni bir taramayı tetiklerdi.
typedef struct { HANDLE dir; OVERLAPPED ov; DWORD buf[4096]; } WatchDir;
static BOOL IgnoredName(const wchar_t *n, int len) {
    if (len >= 3 && !_wcsnicmp(n, L".vd", 3) && (len == 3 || n[3] == L'\\')) return TRUE;
    for (int i = 0; i + 3 < len; i++) if (n[i] == L'\\' && !_wcsnicmp(n + i + 1, L".vd\\", 4)) return TRUE;
    static const wchar_t *ext[] = { L".part", L".ytdl", L".temp", L".tmp" };
    for (int k = 0; k < 4; k++) { int el = lstrlenW(ext[k]); if (len >= el && !_wcsnicmp(n + len - el, ext[k], el)) return TRUE; }
    for (int i = 0; i + 5 < len; i++) if (!_wcsnicmp(n + i, L".part-", 6)) return TRUE;   // yt-dlp parça dosyaları
    return FALSE;
}
static BOOL Arm(WatchDir *w) {
    ResetEvent(w->ov.hEvent);
    return ReadDirectoryChangesW(w->dir, w->buf, sizeof(w->buf), TRUE,
        FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE, NULL, &w->ov, NULL);
}
static DWORD WINAPI WatchThread(LPVOID a) {
    (void)a;
    static WatchDir wd[16];
    for (;;) {
        HANDLE hs[17]; int n = 0, nw = 0;
        hs[n++] = L_watchKick;
        const wchar_t *roots[16]; int nr = 0;
        roots[nr++] = g_root; roots[nr++] = g_dirV; roots[nr++] = g_dirA; roots[nr++] = g_dirR;
        for (int i = 0; i < ExtRootCount() && nr < 16; i++) roots[nr++] = ExtRoot(i);
        for (int i = 0; i < nr && nw < 16; i++) {
            BOOL dup = FALSE;   // aynı ya da üst klasör zaten izleniyorsa atla
            for (int k = 0; k < i; k++) { size_t L = wcslen(roots[k]); if (!_wcsnicmp(roots[i], roots[k], L) && (roots[i][L] == 0 || roots[i][L] == L'\\')) dup = TRUE; }
            if (dup || !roots[i][0]) continue;
            WatchDir *w = &wd[nw];
            w->dir = CreateFileW(roots[i], FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                 OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
            if (w->dir == INVALID_HANDLE_VALUE) continue;
            memset(&w->ov, 0, sizeof(w->ov)); w->ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
            if (!Arm(w)) { CloseHandle(w->ov.hEvent); CloseHandle(w->dir); continue; }
            hs[n++] = w->ov.hEvent; nw++;
        }
        for (;;) {
            DWORD r = WaitForMultipleObjects(n, hs, FALSE, INFINITE);
            if (r == WAIT_OBJECT_0 || r == WAIT_FAILED) break;            // kök listesi değişti: yeniden kur
            int k = (int)(r - WAIT_OBJECT_0) - 1;
            if (k < 0 || k >= nw) break;
            WatchDir *w = &wd[k]; DWORD got = 0;
            BOOL relevant = FALSE;
            if (!GetOverlappedResult(w->dir, &w->ov, &got, FALSE)) relevant = TRUE;
            else if (got == 0) relevant = TRUE;                          // tampon taştı: ne olduğunu bilmiyoruz
            else {
                FILE_NOTIFY_INFORMATION *fi = (FILE_NOTIFY_INFORMATION *)w->buf;
                for (;;) {
                    if (!IgnoredName(fi->FileName, (int)(fi->FileNameLength / sizeof(WCHAR)))) { relevant = TRUE; break; }
                    if (!fi->NextEntryOffset) break;
                    fi = (FILE_NOTIFY_INFORMATION *)((BYTE *)fi + fi->NextEntryOffset);
                }
            }
            if (relevant) { InterlockedExchange(&L_dirty, 1); PostMessageW(g_hwnd, WM_APP_LIBDIRTY, 0, 0); }
            if (!Arm(w)) break;
        }
        for (int i = 0; i < nw; i++) { CancelIo(wd[i].dir); CloseHandle(wd[i].dir); CloseHandle(wd[i].ov.hEvent); }
    }
    return 0;
}
void LibWatchStart(void) {
    if (!L_watchKick) {
        L_watchKick = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (!L_watchKick) return;
        HANDLE thread = CreateThread(NULL, 0, WatchThread, NULL, 0, NULL);
        if (thread) CloseHandle(thread);
        else { CloseHandle(L_watchKick); L_watchKick = NULL; }
    } else SetEvent(L_watchKick);
}
// değişiklikten 700 ms sonra (görünürse) bir kez yenile
void LibOnDirty(void) { if (L_lb && IsWindowVisible(L_lb)) SetTimer(g_hwnd, 11, 700, NULL); }

// Modal menus and prompts pump messages. A refresh can invalidate row indices.
static unsigned libraryRevision;
void LibRefresh(void) {
    if (!L_lb) return;
    if (L_embed) { MetaReload(); OrdReload(); } else DlCheckDestination();
    ++libraryRevision;
    InterlockedExchange(&L_dirty, 0);
#ifdef VD_TEST
    TestLog("LibRefresh");
#endif
    // seçimi yol üzerinden koru
    int sel[4096] = {0}, ns = 0;
    wchar_t **keep = NULL;
    int c = (int)SendMessageW(L_lb, LB_GETSELITEMS, 4096, (LPARAM)sel);
    if (c > 0) {
        keep = (wchar_t **)malloc(sizeof(wchar_t *) * c);
        for (int i = 0; keep && i < c; i++) if (sel[i] >= 0 && sel[i] < nR && R[sel[i]].type == 1) {
            wchar_t *path = _wcsdup(E[R[sel[i]].idx].path);
            if (path) keep[ns++] = path;
        }
    }
    FreeCovers();
    nE = 0;
    wchar_t view[8];
    if (L_inPl) {
        if (!DirExists(L_plPath)) L_inPl = 0;
        else {
            ScanDir(L_plPath, 0, TRUE, NULL, NULL, NULL, NULL);
            CurView(view); for (int i = 0; i < nE; i++) E[i].man = OrdGet(view, E[i].path);
            L_cmpInPl = 1;
            if (nE > 1) qsort(E, nE, sizeof(Ent), L_sort == SORT_MAN ? CmpMan : L_sort == 0 ? CmpName : CmpEnt);
        }
    }
    if (!L_inPl) {
        switch (L_tab) {
        case T_ALL:
            ScanPlaylists();
            ScanDir(g_dirV, 1, TRUE, NULL, NULL, NULL, NULL);
            ScanDir(g_dirA, 2, TRUE, NULL, NULL, NULL, NULL);
            if (lstrcmpiW(g_dirR, g_dirV) && lstrcmpiW(g_dirR, g_dirA)) ScanDir(g_dirR, 0, TRUE, NULL, NULL, NULL, NULL);
            ScanDir(g_dirE, 0, TRUE, NULL, NULL, NULL, NULL);
            ScanExtSingles(0);
            break;
        case T_VID: ScanDir(g_dirV, 1, TRUE, NULL, NULL, NULL, NULL); ScanExtSingles(1); break;
        case T_AUD: ScanDir(g_dirA, 2, TRUE, NULL, NULL, NULL, NULL); ScanExtSingles(2); break;
        case T_PL: ScanPlaylists(); break;
        case T_REC: ScanDir(g_dirR, 0, TRUE, NULL, NULL, NULL, NULL); break;
        case T_ED: ScanDir(g_dirE, 0, TRUE, NULL, NULL, NULL, NULL); break;
        }
        CurView(view); for (int i = 0; i < nE; i++) E[i].man = OrdGet(view, E[i].path);
        L_cmpInPl = 0;
        if (nE > 1) qsort(E, nE, sizeof(Ent), L_sort == SORT_MAN ? CmpMan : CmpEnt);
    }
    BuildRows();
    FillLB();
    for (int k = 0; k < ns; k++) {
        for (int i = 0; i < nR; i++) if (R[i].type == 1 && !lstrcmpiW(E[R[i].idx].path, keep[k])) { SendMessageW(L_lb, LB_SETSEL, TRUE, i); break; }
        free(keep[k]);
    }
    free(keep);
    UpdateHeaderCtls();
    InvalidateRect(g_hwnd, &L_area, FALSE);
}
// yalnızca bilgi güncellendi (küçük resim / süre): yeniden tara ama listeyi titretme
void LibInvalidate(void) { if (L_lb) InvalidateRect(L_lb, NULL, FALSE); }
void LibOnMeta(void) {
    if (!L_lb || !IsWindowVisible(L_lb)) return;
    for (int i = 0; i < nE; i++) if (!E[i].isPl) FillFromMeta(&E[i]);
    InvalidateRect(L_lb, NULL, FALSE);
    InvalidateRect(g_hwnd, &L_area, FALSE);
}

// ---------- seçim yardımcıları ----------
static int SelEnts(int *out, int cap) {
    int sel[4096] = {0};
    int c = (int)SendMessageW(L_lb, LB_GETSELITEMS, 4096, (LPARAM)sel), k = 0;
    for (int i = 0; i < c && k < cap; i++) if (sel[i] < nR && R[sel[i]].type == 1) out[k++] = R[sel[i]].idx;
    return k;
}
static void PlayItems(PItem *items, int n, int start, const wchar_t *title, BOOL newTab) {
    if (L_embed) PlayerPlayHere(items, n, start, title); else OpenPlayer(items, n, start, title, newTab);
}
static void PlayFrom(int entIdx, BOOL onlySel, BOOL newTab) {
    // görünümdeki dosyalardan (listeler hariç) oynatma listesi kur
    PItem *arr = (PItem *)malloc(sizeof(PItem) * (nR + 1));
    if (!arr) return;
    int n = 0, start = 0;
    if (onlySel) {
        int s[4096], c = SelEnts(s, 4096);
        for (int i = 0; i < c; i++) if (!E[s[i]].isPl) { lstrcpynW(arr[n].path, E[s[i]].path, MAX_PATH); lstrcpynW(arr[n].name, E[s[i]].name, MAX_PATH); n++; }
    } else {
        for (int i = 0; i < nR; i++) {
            if (R[i].type != 1 || E[R[i].idx].isPl) continue;
            if (R[i].idx == entIdx) start = n;
            lstrcpynW(arr[n].path, E[R[i].idx].path, MAX_PATH); lstrcpynW(arr[n].name, E[R[i].idx].name, MAX_PATH); n++;
        }
    }
    const wchar_t *title = L_inPl ? L_plName : TR(TABNAMES[L_tab]);
    if (n) PlayItems(arr, n, start, title, newTab); else Msg(NULL, TR(L"Oynatılacak video yok."), MB_ICONINFORMATION);
    free(arr);
}
static void PlayPlaylistDir(const wchar_t *dir, const wchar_t *name, BOOL newTab) {
    // geçici tarama
    Ent *bakE = E; int bakN = nE, bakCap = capE;
    E = NULL; nE = 0; capE = 0;
    ScanDir(dir, 0, TRUE, NULL, NULL, NULL, NULL);
    for (int i = 0; i < nE; i++) E[i].man = OrdGet(L"P", E[i].path);
    L_cmpInPl = 1;
    if (nE > 1) qsort(E, nE, sizeof(Ent), L_sort == SORT_MAN ? CmpMan : CmpName);
    PItem *arr = (PItem *)malloc(sizeof(PItem) * (nE + 1));
    for (int i = 0; arr && i < nE; i++) { lstrcpynW(arr[i].path, E[i].path, MAX_PATH); lstrcpynW(arr[i].name, E[i].name, MAX_PATH); }
    int n = nE;
    free(E); E = bakE; nE = bakN; capE = bakCap;
    if (!arr) return;
    if (n) PlayItems(arr, n, 0, name, newTab); else Msg(NULL, TR(L"Bu oynatma listesinde video yok."), MB_ICONINFORMATION);
    free(arr);
}
static void EnterPl(int entIdx) {
    lstrcpynW(L_plPath, E[entIdx].path, MAX_PATH);
    lstrcpynW(L_plName, E[entIdx].name, MAX_PATH);
    L_inPl = 1;
    SendMessageW(L_lb, LB_SETSEL, FALSE, -1);
    SendMessageW(L_lb, LB_SETTOPINDEX, 0, 0);
    LibRefresh();
}
static void LeavePl(void) { if (!L_inPl) return; L_inPl = 0; SendMessageW(L_lb, LB_SETSEL, FALSE, -1); LibRefresh(); }
static void Activate(int row, BOOL newTab) {
    if (row < 0 || row >= nR || R[row].type != 1) return;
    int e = R[row].idx;
    if (!E[e].isPl) PlayFrom(e, FALSE, newTab);
    else if (newTab) PlayPlaylistDir(E[e].path, E[e].name, TRUE);
    else EnterPl(e);
}

// ---------- dosya işlemleri ----------
static BOOL UniqueTarget(const wchar_t *dir, const wchar_t *fname, wchar_t *out) {
    const wchar_t *dot = wcsrchr(fname, L'.');
    if (!dot) dot = fname + wcslen(fname);
    for (int i = 1; i < 1000; ++i) {
        wchar_t nm[MAX_PATH];
        int n = i == 1 ? _snwprintf(nm, MAX_PATH, L"%ls", fname)
                       : _snwprintf(nm, MAX_PATH, L"%.*ls (%d)%ls", (int)(dot - fname), fname, i, dot);
        if (n <= 0 || n >= MAX_PATH || wcslen(dir) + n + 2 > MAX_PATH) return FALSE;
        PathJoin(out, dir, nm);
        if (GetFileAttributesW(out) == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    return FALSE;
}
// Yalnızca aynı adlı resim ve altyazılar. "Film.2.srt" veya "Film.notlar.txt"
// gibi başka dosyaları "Film.mp4" ile birlikte değiştirme.
static BOOL SidecarSuffix(const wchar_t *suffix) {
    static const wchar_t *const images[] = { L".jpg", L".jpeg", L".png", L".webp", L".bmp" };
    static const wchar_t *const subs[] = { L".srt", L".vtt", L".ass", L".ssa", L".sub", L".idx", L".sup" };
    if (*suffix != L'.') return FALSE;
    for (size_t i = 0; i < ARRAYSIZE(images); i++) if (!_wcsicmp(suffix, images[i])) return TRUE;
    const wchar_t *ext = wcsrchr(suffix, L'.');
    BOOL sub = FALSE;
    for (size_t i = 0; i < ARRAYSIZE(subs); i++) if (!_wcsicmp(ext, subs[i])) sub = TRUE;
    if (!sub || ext == suffix) return sub;
    const wchar_t *p = suffix + 1;
    // Dil etiketi (tr, eng, en-US, zh-Hans, en-orig) ve isteğe bağlı niteleyici.
    size_t len = wcsspn(p, L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
    if (len == 2 || len == 3) {
        p += len;
        while (*p == L'-' || *p == L'_') {
            len = wcsspn(++p, L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
            if (!len || len > 8) return FALSE;
            p += len;
        }
        if (p == ext) return TRUE;
        if (*p++ != L'.') return FALSE;
    }
    return (ext - p == 6 && !_wcsnicmp(p, L"forced", 6)) || (ext - p == 3 && !_wcsnicmp(p, L"sdh", 3));
}
typedef struct { wchar_t from[MAX_PATH], to[MAX_PATH]; } Sidecar;
static BOOL MoveMediaFiles(const wchar_t *src, const wchar_t *dst, DWORD flags) {
    const wchar_t *file = wcsrchr(src, L'\\'), *dot = wcsrchr(src, L'.'), *newDot = wcsrchr(dst, L'.');
    if (!file || !dot || dot <= file + 1 || !newDot) return FALSE;
    size_t stem = dot - (file + 1), dirLen = file + 1 - src, newLen = newDot - dst;
    wchar_t pat[MAX_PATH];
    wmemcpy(pat, src, dot - src);
    wcscpy(pat + (dot - src), L".*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    Sidecar *files = NULL;
    size_t n = 0;
    DWORD error = ERROR_SUCCESS;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || _wcsnicmp(fd.cFileName, file + 1, stem)) continue;
        const wchar_t *suffix = fd.cFileName + stem;
        if (!SidecarSuffix(suffix)) continue;
        if (dirLen + wcslen(fd.cFileName) >= MAX_PATH || newLen + wcslen(suffix) >= MAX_PATH) {
            error = ERROR_FILENAME_EXCED_RANGE; break;
        }
        Sidecar *more = realloc(files, (n + 1) * sizeof(*files));
        if (!more) { error = ERROR_NOT_ENOUGH_MEMORY; break; }
        files = more;
        wmemcpy(files[n].from, src, dirLen);
        wcscpy(files[n].from + dirLen, fd.cFileName);
        wmemcpy(files[n].to, dst, newLen);
        wcscpy(files[n].to + newLen, suffix);
        if (lstrcmpiW(files[n].from, files[n].to) && GetFileAttributesW(files[n].to) != INVALID_FILE_ATTRIBUTES) {
            error = ERROR_ALREADY_EXISTS; break;
        }
        n++;
    } while (FindNextFileW(h, &fd));
    if (!error && GetLastError() != ERROR_NO_MORE_FILES) error = GetLastError();
    FindClose(h);
    // Önce listeyi tamamla; dizini tararken değiştirme. Hata olursa önceki adlara dön.
    size_t moved = 0;
    while (!error && moved < n) {
        if (!MoveFileExW(files[moved].from, files[moved].to, flags)) { error = GetLastError(); break; }
        moved++;
    }
    if (!error && !MoveFileExW(src, dst, flags)) error = GetLastError();
    if (error) while (moved) {
        moved--;
        MoveFileExW(files[moved].to, files[moved].from, flags);
    }
    free(files);
    if (error) SetLastError(error);
    return error == ERROR_SUCCESS;
}
static BOOL LibMoveFile(const wchar_t *src, const wchar_t *dstDir) {
    const wchar_t *bs = wcsrchr(src, L'\\');
    wchar_t dst[MAX_PATH];
    if (!UniqueTarget(dstDir, bs ? bs + 1 : src, dst)) return FALSE;
    PlayerRelease(src);
    if (!MoveMediaFiles(src, dst, MOVEFILE_COPY_ALLOWED)) return FALSE;
    MetaMoved(src, dst);
    ShrinkMoved(src, dst);
    return TRUE;
}
static BOOL Recycle(const wchar_t **paths, int n) {
    size_t total = 2;
    for (int i = 0; i < n; i++) total += wcslen(paths[i]) + 1;
    wchar_t *buf = (wchar_t *)calloc(total, sizeof(wchar_t)), *p = buf;
    if (!buf) return FALSE;
    for (int i = 0; i < n; i++) { wcscpy(p, paths[i]); p += wcslen(paths[i]) + 1; }
    SHFILEOPSTRUCTW op; memset(&op, 0, sizeof(op));
    op.hwnd = g_hwnd; op.wFunc = FO_DELETE; op.pFrom = buf;
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
    int r = SHFileOperationW(&op);
    free(buf);
    return r == 0 && !op.fAnyOperationsAborted;
}
static void ShowInFolder(const wchar_t *path) {
    wchar_t args[MAX_PATH + 32];
    wsprintfW(args, L"/select,\"%s\"", path);
    ExplorerOpen(args);
}
// "Video (indirilenler)" klasörüne taşınan ses dosyası ses klasörüne gider; yoksa kitaplığın hiçbir sekmesinde görünmezdi
static const wchar_t *MoveDir(const wchar_t *src, const wchar_t *target) {
    if (!IsAudioExt(src) || lstrcmpiW(target, g_dirV)) return target;
    SHCreateDirectoryExW(NULL, g_dirA, NULL);
    return g_dirA;
}
static BOOL InDir(const wchar_t *file, const wchar_t *dir) {
    const wchar_t *bs = wcsrchr(file, L'\\'); size_t L = wcslen(dir);
    return bs && (size_t)(bs - file) == L && CompareStringOrdinal(file, (int)L, dir, (int)L, TRUE) == CSTR_EQUAL;
}
static void MoveEntsTo(int *ents, int n, const wchar_t *target) {
    SHCreateDirectoryExW(NULL, target, NULL);
    // Taşıma sırasında iletiler işlenebilir ve kitaplık yenilenip E değişebilir: yollar baştan kopyalanır.
    typedef struct { wchar_t path[MAX_PATH]; BOOL isPl; } Item;
    Item *items = calloc(n > 0 ? n : 1, sizeof(*items));
    if (!items) return;
    for (int i = 0; i < n; i++) { lstrcpynW(items[i].path, E[ents[i]].path, MAX_PATH); items[i].isPl = E[ents[i]].isPl; }
    int moved = 0, same = 0;
    for (int i = 0; i < n; i++) {
        const Item *e = &items[i];
        if (e->isPl) {
            if (!lstrcmpiW(e->path, target)) continue;
            PlayerRelease(e->path);
            wchar_t pat[MAX_PATH], full[MAX_PATH]; PathJoin(pat, e->path, L"*");
            WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
            if (h == INVALID_HANDLE_VALUE) continue;
            BOOL complete = TRUE;
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || !IsMediaExt(fd.cFileName)) continue;
                if (wcslen(e->path) + wcslen(fd.cFileName) + 2 > MAX_PATH) { complete = FALSE; continue; }
                PathJoin(full, e->path, fd.cFileName);
                if (LibMoveFile(full, MoveDir(full, target))) moved++; else complete = FALSE;
            } while (FindNextFileW(h, &fd));
            if (GetLastError() != ERROR_NO_MORE_FILES) complete = FALSE;
            FindClose(h);
            if (!complete) continue;
            wchar_t cv[MAX_PATH], tc[MAX_PATH]; CoverPath(e->path, cv); CoverPath(target, tc);
            if (FileExists(cv)) {
                if (!FileExists(tc)) MoveFileW(cv, tc);
                else { const wchar_t *paths[] = { cv }; Recycle(paths, 1); }
            }
            RemoveDirectoryW(e->path);
        } else {
            const wchar_t *to = MoveDir(e->path, target);
            if (InDir(e->path, to)) same++;   // zaten orada: "ad (2)" diye yeniden adlandırma
            else if (LibMoveFile(e->path, to)) moved++;
        }
    }
    free(items);
    if (same == n) return;
    wchar_t st[400]; const wchar_t *bs = wcsrchr(target, L'\\');
    wsprintfW(st, TR(L"%d video \"%.150s\" listesine taşındı."), moved, bs ? bs + 1 : target);
    SetStatusText(st);
    LibRefresh();
}
static BOOL NewListDir(const wchar_t *def, wchar_t *outDir) {
    wchar_t name[MAX_PATH];
    if (!AskName(NULL, TR(L"Oynatma listesinin adı (var olan bir adsa ona eklenir):"), def, name)) return FALSE;
    if (wcslen(g_dirP) + wcslen(name) + 2 > MAX_PATH) return FALSE;
    PathJoin(outDir, g_dirP, name);
    SHCreateDirectoryExW(NULL, outDir, NULL);
    return DirExists(outDir);
}
static void DeleteEnts(int *ents, int n) {
    if (n == 0) { Msg(NULL, TR(L"Önce silmek istediğin öğeleri seç."), MB_ICONINFORMATION); return; }
    wchar_t q[700];
    if (n == 1) {
        if (E[ents[0]].isPl) wsprintfW(q, TR(L"\"%.200s\" oynatma listesi ve içindeki %d video silinsin mi?\n\nGeri dönüşüm kutusuna taşınır."), E[ents[0]].name, E[ents[0]].count);
        else wsprintfW(q, TR(L"\"%.200s\" silinsin mi?\n\nGeri dönüşüm kutusuna taşınır."), E[ents[0]].name);
    } else wsprintfW(q, TR(L"Seçilen %d öğe silinsin mi?\n\nGeri dönüşüm kutusuna taşınır."), n);
    // Keep the exact paths confirmed by the user even if a rescan reorders E.
    wchar_t (*snapshot)[MAX_PATH] = calloc(n, sizeof(*snapshot));
    const wchar_t **paths = malloc(sizeof(*paths) * n);
    if (!snapshot || !paths) { free(snapshot); free(paths); return; }
    for (int i = 0; i < n; i++) {
        lstrcpynW(snapshot[i], E[ents[i]].path, MAX_PATH);
        paths[i] = snapshot[i];
    }
    if (Msg(NULL, q, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
        free(snapshot); free(paths); return;
    }
    for (int i = 0; i < n; i++) PlayerRelease(paths[i]);
    BOOL ok = Recycle(paths, n);
    free(paths); free(snapshot);
    SetStatusText(ok ? TR(L"Silindi (geri dönüşüm kutusunda).") : TR(L"Bazı öğeler silinemedi."));
    LibRefresh();
}
static BOOL DoRenamePl(const Ent *op, const wchar_t *name);
static void RenamePl(int e) {
    Ent original = E[e];
    if (original.ext) { Msg(NULL, TR(L"Bu liste 4K Video Downloader+ kitaplığından geliyor; adını o programda değiştirebilirsin."), MB_ICONINFORMATION); return; }
    wchar_t name[MAX_PATH];
    if (!AskName(NULL, TR(L"Oynatma listesinin yeni adı:"), original.name, name)) return;
    DoRenamePl(&original, name);
}
static BOOL DoRenamePl(const Ent *op, const wchar_t *name) {
    Ent original = *op;
    wchar_t dst[MAX_PATH], parent[MAX_PATH];
    lstrcpynW(parent, original.path, MAX_PATH); { wchar_t *bs = wcsrchr(parent, L'\\'); if (bs) *bs = 0; }
    if (wcslen(parent) + wcslen(name) + 2 > MAX_PATH) { Msg(NULL, TR(L"Bu ad çok uzun."), MB_ICONINFORMATION); return FALSE; }
    PathJoin(dst, parent, name);
    if (!lstrcmpW(dst, original.path)) return FALSE;
    if (lstrcmpiW(dst, original.path) && DirExists(dst)) { Msg(NULL, TR(L"Bu adda bir liste zaten var."), MB_ICONINFORMATION); return FALSE; }
    PlayerRelease(original.path);
    // listedeki dosyaların kayıtlarını yeni yola taşı
    wchar_t old[MAX_PATH]; lstrcpynW(old, original.path, MAX_PATH);
    if (!MoveFileW(old, dst)) {
        wchar_t m[600]; DWORD le = GetLastError();
        _snwprintf(m, 599, TR(L"Yeniden adlandırılamadı: %ls"), le == ERROR_SHARING_VIOLATION || le == ERROR_ACCESS_DENIED ? TR(L"listedeki bir dosya başka bir programda açık. O programı kapatıp tekrar dene.") : TR(L"Windows bu adı kabul etmedi.")); m[599] = 0;
        Msg(NULL, m, MB_ICONWARNING); return FALSE;
    }
    wchar_t pat[MAX_PATH], a[MAX_PATH], b[MAX_PATH]; PathJoin(pat, dst, L"*");
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) { PathJoin(a, old, fd.cFileName); PathJoin(b, dst, fd.cFileName); MetaMoved(a, b); } } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    OrdRename(old, dst);
    ShrinkMoved(old, dst);
    DlPlaylistRenamed(old, dst);
    if (L_inPl && !lstrcmpiW(L_plPath, old)) { lstrcpynW(L_plPath, dst, MAX_PATH); lstrcpynW(L_plName, name, MAX_PATH); }
    SetStatusText(TR(L"Yeniden adlandırıldı."));
    LibRefresh();
    return TRUE;
}
// videonun adını değiştir: aynı adlı altyazı/küçük resim dosyaları (ör. "ad.tr.srt") da birlikte değişir
static BOOL DoRenameFile(const Ent *op, const wchar_t *name);
static void RenameFileEnt(int e) {
    Ent original = E[e];
    wchar_t name[MAX_PATH];
    if (!AskName(NULL, TR(L"Videonun yeni adı:"), original.name, name)) return;
    DoRenameFile(&original, name);
}
static BOOL DoRenameFile(const Ent *op, const wchar_t *name) {
    Ent original = *op;
    wchar_t dir[MAX_PATH]; lstrcpynW(dir, original.path, MAX_PATH);
    wchar_t *bs = wcsrchr(dir, L'\\'); if (!bs) return FALSE; *bs = 0;
    const wchar_t *ext = wcsrchr(original.path, L'.'); if (!ext || wcschr(ext, L'\\')) ext = L"";
    wchar_t fname[MAX_PATH], dst[MAX_PATH];
    if (wcslen(name) + wcslen(ext) + wcslen(dir) + 2 > MAX_PATH) { Msg(NULL, TR(L"Bu ad çok uzun."), MB_ICONINFORMATION); return FALSE; }
    wsprintfW(fname, L"%s%s", name, ext); PathJoin(dst, dir, fname);
    if (!lstrcmpW(dst, original.path)) return FALSE;
    if (lstrcmpiW(dst, original.path) && GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) { Msg(NULL, TR(L"Bu klasörde bu adda bir dosya zaten var."), MB_ICONINFORMATION); return FALSE; }
    PlayerRelease(original.path);
    if (!MoveMediaFiles(original.path, dst, 0)) {
        wchar_t m[600]; DWORD le = GetLastError();
        if (le == ERROR_ALREADY_EXISTS || le == ERROR_FILE_EXISTS) { Msg(NULL, TR(L"Bu klasörde bu adda bir dosya zaten var."), MB_ICONINFORMATION); return FALSE; }
        if (le == ERROR_FILENAME_EXCED_RANGE) { Msg(NULL, TR(L"Bu ad çok uzun."), MB_ICONINFORMATION); return FALSE; }
        _snwprintf(m, 599, TR(L"Yeniden adlandırılamadı: %ls"), le == ERROR_SHARING_VIOLATION || le == ERROR_ACCESS_DENIED ? TR(L"dosya başka bir programda açık (ör. editör ya da küçültme). Kapatıp tekrar dene.") : TR(L"Windows bu adı kabul etmedi.")); m[599] = 0;
        Msg(NULL, m, MB_ICONWARNING); return FALSE;
    }
    MetaMoved(original.path, dst);
    OrdRename(original.path, dst);
    ShrinkMoved(original.path, dst);
    SetStatusText(TR(L"Yeniden adlandırıldı."));
    LibRefresh();
    return TRUE;
}
// ---------- küçük resim ve liste kapağı ----------
static BOOL PickImage(wchar_t *out) {
    out[0] = 0;
    OPENFILENAMEW of = { sizeof(of) }; of.hwndOwner = g_hwnd; of.lpstrFile = out; of.nMaxFile = MAX_PATH;
    of.lpstrFilter = TR(L"Resimler (*.jpg, *.png, *.webp, *.bmp)\0*.jpg;*.jpeg;*.png;*.webp;*.bmp;*.gif\0Tüm dosyalar\0*.*\0");
    of.lpstrTitle = TR(L"Küçük resim olarak kullanılacak resmi seç");
    of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&of);
}
static BOOL ParseTime(const wchar_t *t, double *out) {
    double seconds = 0;
    while (*t == L' ') t++;
    for (int field = 0; ; field++) {
        if (field > 2 || *t < L'0' || *t > L'9') return FALSE;
        double part = 0;
        while (*t >= L'0' && *t <= L'9') part = part * 10 + (*t++ - L'0');
        if (field && part >= 60) return FALSE;
        seconds = seconds * 60 + part;
        if (*t != L':') break;
        t++;
    }
    if (*t == L'.' || *t == L',') {
        t++;
        if (*t < L'0' || *t > L'9') return FALSE;
        double f = 0.1;
        while (*t >= L'0' && *t <= L'9') { seconds += (*t++ - L'0') * f; f /= 10; }
    }
    while (*t == L' ') t++;
    if (*t || seconds > 1e8) return FALSE;
    *out = seconds;
    return TRUE;
}
static void ThumbFromImage(const wchar_t *path) {
    wchar_t img[MAX_PATH];
    if (!PickImage(img)) return;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    if (MetaSetThumb(path, img, -1)) { SetStatusText(TR(L"Küçük resim değiştirildi.")); LibInvalidate(); }
    else Msg(NULL, TR(L"Bu resim okunamadı. JPG, PNG, WEBP ya da BMP biçiminde bir resim seç."), MB_ICONWARNING);
}
static void ThumbFromFrame(const wchar_t *path, double dur) {
    wchar_t t[64], def[32]; FmtTime(dur > 0 ? dur * 0.25 : 0, def);
    if (!AskText(NULL, TR(L"Videonun hangi anı küçük resim olsun? (dakika:saniye, ör. 1:25)"), def, t, ARRAYSIZE(t))) return;
    double at = 0;
    if (!ParseTime(t, &at) || (dur > 0 && at >= dur)) { Msg(NULL, TR(L"Bu zaman videoda yok. Dakika:saniye biçiminde yaz, ör. 1:25."), MB_ICONINFORMATION); return; }
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    if (MetaSetThumb(path, NULL, at)) { SetStatusText(TR(L"Küçük resim değiştirildi.")); LibInvalidate(); }
    else Msg(NULL, TR(L"Bu andan kare alınamadı."), MB_ICONWARNING);
}
static void CoverFromImage(const wchar_t *dir) {
    wchar_t img[MAX_PATH], cv[MAX_PATH];
    if (!PickImage(img)) return;
    SetCursor(LoadCursor(NULL, IDC_WAIT));
    CoverPath(dir, cv);
    if (MetaMakeThumb(img, -1, cv)) { SetFileAttributesW(cv, FILE_ATTRIBUTE_HIDDEN); SetStatusText(TR(L"Liste kapağı değiştirildi.")); LibRefresh(); }
    else Msg(NULL, TR(L"Bu resim okunamadı. JPG, PNG, WEBP ya da BMP biçiminde bir resim seç."), MB_ICONWARNING);
}
static void CoverFromVideo(const wchar_t *dir, const wchar_t *video) {
    wchar_t src[MAX_PATH], cv[MAX_PATH];
    if (!MetaThumbFile(video, src)) { Msg(NULL, TR(L"Bu videonun küçük resmi henüz hazır değil. Birkaç saniye sonra tekrar dene."), MB_ICONINFORMATION); return; }
    CoverPath(dir, cv);
    SetFileAttributesW(cv, FILE_ATTRIBUTE_NORMAL);
    if (CopyFileW(src, cv, FALSE)) { SetFileAttributesW(cv, FILE_ATTRIBUTE_HIDDEN); SetStatusText(TR(L"Liste kapağı değiştirildi.")); }
    else Msg(NULL, TR(L"Liste kapağı kaydedilemedi."), MB_ICONWARNING);
}
static void CoverReset(const wchar_t *dir) {
    wchar_t cv[MAX_PATH]; CoverPath(dir, cv);
    if (!DeleteFileW(cv)) { Msg(NULL, TR(L"Bazı öğeler silinemedi."), MB_ICONWARNING); return; }
    SetStatusText(TR(L"Liste kapağı varsayılana döndü.")); LibRefresh();
}
// ---------- elle sıralama ----------
static void SetSortLabel(void) { wchar_t t[160]; wsprintfW(t, TR(L"Sırala: %s  ▾"), TR(SORTNAMES[L_sort])); SetWindowTextW(L_sortBtn, t); InvalidateRect(L_sortBtn, NULL, FALSE); }
// ents: taşınacak öğeler; insRow: önüne yerleştirilecek satır (nR: en sona). Görünen sıra kaydedilir.
static BOOL ReorderTo(int *ents, int n, int insRow) {
    if (L_search[0]) { Msg(NULL, TR(L"Sırayı değiştirmek için önce aramayı temizle."), MB_ICONINFORMATION); return FALSE; }
    if (n <= 0) return FALSE;
    int *seq = (int *)malloc(sizeof(int) * (nR + 1)), *mark = (int *)calloc(nE + 1, sizeof(int));
    if (!seq || !mark) { free(seq); free(mark); return FALSE; }
    for (int i = 0; i < n; i++) if (ents[i] >= 0 && ents[i] < nE) mark[ents[i]] = 1;
    int k = 0, pos = 0;
    for (int r = 0; r < nR; r++) if (R[r].type == 1 && !mark[R[r].idx]) { if (r < insRow) pos++; seq[k++] = R[r].idx; }
    int m = 0, *moved = (int *)malloc(sizeof(int) * (n + 1));
    if (!moved) { free(seq); free(mark); return FALSE; }
    for (int r = 0; r < nR; r++) if (R[r].type == 1 && mark[R[r].idx]) moved[m++] = R[r].idx;
    wchar_t view[8]; CurView(view);
    int ord = 1;
    for (int i = 0; i < pos; i++) OrdSet(view, E[seq[i]].path, ord++);
    for (int i = 0; i < m; i++) OrdSet(view, E[moved[i]].path, ord++);
    for (int i = pos; i < k; i++) OrdSet(view, E[seq[i]].path, ord++);
    free(seq); free(mark); free(moved);
    if (!OrdCommit()) return FALSE;
    if (L_sort != SORT_MAN) { L_sort = SORT_MAN; SaveSettingInt(L"KitaplikSirala", L_sort); SetSortLabel(); }
    LibRefresh();
    return TRUE;
}
static int RowOfEnt(int e) { for (int r = 0; r < nR; r++) if (R[r].type == 1 && R[r].idx == e) return r; return -1; }
static void MoveSel(int cmd) {
    int ents[4096], n = SelEnts(ents, 4096);
    if (!n) return;
    int first = nR, last = -1;
    for (int i = 0; i < n; i++) { int r = RowOfEnt(ents[i]); if (r < 0) continue; if (r < first) first = r; if (r > last) last = r; }
    int firstEnt = 0; while (firstEnt < nR && R[firstEnt].type != 1) firstEnt++;
    int ins = -1;
    if (cmd == M_TOP) ins = firstEnt;
    else if (cmd == M_BOTTOM) ins = nR;
    else if (cmd == M_UP) { int r = first - 1; while (r >= 0 && R[r].type == 1 && SendMessageW(L_lb, LB_GETSEL, r, 0) > 0) r--; if (r >= firstEnt) ins = r; }
    else { int r = last + 1; while (r < nR && SendMessageW(L_lb, LB_GETSEL, r, 0) > 0) r++; if (r < nR) ins = r + 1; }
    if (ins < 0) return;
    if (!ReorderTo(ents, n, ins)) return;
    int sel[1] = { -1 };
    if (SendMessageW(L_lb, LB_GETSELITEMS, 1, (LPARAM)sel) == 1 && sel[0] >= 0) {
        SendMessageW(L_lb, LB_SETCARETINDEX, sel[0], FALSE);
        RECT ir, cr; GetClientRect(L_lb, &cr);
        if (SendMessageW(L_lb, LB_GETITEMRECT, sel[0], (LPARAM)&ir) != LB_ERR && (ir.top < 0 || ir.bottom > cr.bottom)) SendMessageW(L_lb, LB_SETTOPINDEX, sel[0], 0);
    }
}
static void ShowDetails(int e) {
    Ent *x = &E[e];
    static wchar_t t[2400]; wchar_t a[32], b[32];
    FmtSize(x->size, a); FmtTime(x->dur, b);
    if (x->isPl) _snwprintf(t, 2399, TR(L"Oynatma listesi: %s\n\nVideo sayısı: %d\nToplam süre: %s\nToplam boyut: %s\nKonum: %s"), x->name, x->count, b, a, x->path);
    else {
        wchar_t fps[16] = L"-"; if (x->fps > 0) wsprintfW(fps, L"%d", (int)(x->fps + 0.5));
        SYSTEMTIME st; FILETIME ft; ft.dwLowDateTime = (DWORD)x->added; ft.dwHighDateTime = (DWORD)(x->added >> 32);
        FILETIME lft; FileTimeToLocalFileTime(&ft, &lft); FileTimeToSystemTime(&lft, &st);
        _snwprintf(t, 2399, TR(L"%s\n\nSüre: %s\nBoyut: %s\nÇözünürlük: %dx%d\nKare hızı: %s fps\nKodek: %s\nKanal: %s\nEklenme: %02d.%02d.%04d %02d:%02d\nKaynak: %s\nKonum: %s"),
                  x->name, b, a, x->w, x->h, fps, x->vcodec[0] ? x->vcodec : L"-", x->channel[0] ? x->channel : L"-",
                  st.wDay, st.wMonth, st.wYear, st.wHour, st.wMinute, x->url[0] ? x->url : L"-", x->path);
    }
    Msg(NULL, t, MB_ICONINFORMATION);
}

// ---------- menüler ----------
static void AddTargets(HMENU sub, const wchar_t *skip) {
    int n = 0;
    struct { const wchar_t *dir; const wchar_t *name; } fixed[3] = { { g_dirV, TR(L"Video (indirilenler)") }, { g_dirR, TR(L"Kayıtlar") }, { g_dirE, TR(L"Düzenlenenler") } };
    for (int i = 0; i < 3; i++) if (!skip || lstrcmpiW(skip, fixed[i].dir)) AppendMenuW(sub, MF_STRING, M_MOVE_BASE + 900 + i, fixed[i].name);
    AppendMenuW(sub, MF_SEPARATOR, 0, NULL);
    wchar_t pat[MAX_PATH]; PathJoin(pat, g_dirP, L"*");
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
            wchar_t full[MAX_PATH]; PathJoin(full, g_dirP, fd.cFileName);
            if (skip && !lstrcmpiW(skip, full)) continue;
            if (n < 800) AppendMenuW(sub, MF_STRING, M_MOVE_BASE + n, MenuEsc(fd.cFileName));
            n++;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (n) AppendMenuW(sub, MF_SEPARATOR, 0, NULL);
    AppendMenuW(sub, MF_STRING, M_NEWLIST, TR(L"+ Yeni oynatma listesi..."));
}
static BOOL TargetFromCmd(HMENU sub, int cmd, wchar_t *out) {
    if (cmd > M_MOVE_BASE + 902) return FALSE;
    if (cmd >= M_MOVE_BASE + 900) { const wchar_t *d[3] = { g_dirV, g_dirR, g_dirE }; lstrcpynW(out, d[cmd - M_MOVE_BASE - 900], MAX_PATH); return TRUE; }
    wchar_t nm[MAX_PATH * 2];
    if (GetMenuStringW(sub, cmd, nm, ARRAYSIZE(nm), MF_BYCOMMAND) > 0 && (MenuUnesc(nm), TRUE) && wcslen(g_dirP) + wcslen(nm) + 2 <= MAX_PATH) { PathJoin(out, g_dirP, nm); return TRUE; }
    return FALSE;
}

// ---------- dosya küçültme: işi shrink.c'deki arka plan kuyruğu yapar ----------
static void StartShrink(wchar_t (*list)[MAX_PATH], int n) {
    if (!n) { free(list); return; }
    if (!g_ready) { free(list); Msg(NULL, TR(L"Program hâlâ hazırlanıyor, birkaç saniye sonra tekrar dene."), MB_ICONINFORMATION); return; }
    wchar_t q[600];
    wsprintfW(q, TR(L"%d video en verimli biçimle (AV1) yeniden sıkıştırılacak. Görüntü kalitesi gözle neredeyse aynı kalır, dosya genelde yarı yarıya ya da daha fazla küçülür. "
                 L"Zaten verimli olan dosyalara dokunulmaz.\n\nİşlem arka planda, en düşük öncelikte yapılır; bilgisayarı kullanmaya devam edebilirsin. Ekran kaydı başlarsa küçültme bekler.\n\n"
                 L"Orijinal dosyalar Geri Dönüşüm Kutusu'na gönderilir (istersen geri alabilirsin).\n\nDevam edilsin mi?"), n);
    if (Msg(NULL, q, MB_YESNO | MB_ICONQUESTION) != IDYES) { free(list); return; }
    for (int i = 0; i < n; i++) ShrinkAdd(list[i], 0);
    free(list);
    SetStatusText(TR(L"Küçültme sıraya alındı. Arka planda yapılacak."));
}
static void PageMenu(int row, POINT pt) {
    int e = R[row].idx; BOOL pl = E[e].isPl;
    unsigned revision = libraryRevision;
    HMENU m = CreatePopupMenu();
    if (pl) AppendMenuW(m, MF_STRING, M_ENTER, TR(L"Listeyi aç"));
    AppendMenuW(m, MF_STRING, M_PLAY, pl ? TR(L"Tümünü oynat") : TR(L"Oynat"));
    if (!pl && SendMessageW(L_lb, LB_GETSELCOUNT, 0, 0) > 1) AppendMenuW(m, MF_STRING, M_PLAYSEL, TR(L"Sadece seçilenleri oynat"));
    AppendMenuW(m, MF_STRING, M_SHOW, TR(L"Klasörde göster"));
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, NULL);
    DestroyMenu(m);
    if (revision != libraryRevision) return;
    if (cmd == M_ENTER) EnterPl(e);
    else if (cmd == M_PLAY) { if (pl) PlayPlaylistDir(E[e].path, E[e].name, FALSE); else PlayFrom(e, FALSE, FALSE); }
    else if (cmd == M_PLAYSEL) PlayFrom(e, TRUE, FALSE);
    else if (cmd == M_SHOW) ShowInFolder(E[e].path);
}
static void ItemMenu(int row, POINT pt) {
    if (row < 0 || row >= nR || R[row].type != 1) return;
    if (L_embed) { PageMenu(row, pt); return; }
    int e = R[row].idx;
    int ents[4096], n = SelEnts(ents, 4096);
    if (n == 0) { ents[0] = e; n = 1; }
    unsigned revision = libraryRevision;
    Ent *x = &E[e];
    HMENU m = CreatePopupMenu(), sub = CreatePopupMenu();
    if (x->isPl) {
        AppendMenuW(m, MF_STRING, M_ENTER, TR(L"Listeyi aç"));
        AppendMenuW(m, MF_STRING, M_PLAY, TR(L"Tümünü oynat"));
        AppendMenuW(m, MF_STRING, M_PLAYTAB, TR(L"Yeni sekmede oynat\tCtrl+Enter"));
    } else {
        AppendMenuW(m, MF_STRING, M_PLAY, TR(L"Oynat"));
        AppendMenuW(m, MF_STRING, M_PLAYTAB, TR(L"Yeni sekmede oynat\tCtrl+Enter"));
        if (n > 1) AppendMenuW(m, MF_STRING, M_PLAYSEL, TR(L"Sadece seçilenleri oynat"));
    }
    if (!x->isPl && IsVideoExt(x->path)) AppendMenuW(m, MF_STRING, M_EDIT, n > 1 ? TR(L"Seçilenleri editöre ekle") : TR(L"Editöre ekle"));
    HMENU conv = CreatePopupMenu();
    if (!x->isPl && IsVideoExt(x->path)) AppendMenuW(conv, MF_STRING, M_SHARE, n > 1 ? TR(L"Seçilenleri paylaşmak için kaydet (her bilgisayarda ek ayarsız açılır)") : TR(L"Paylaşmak için kaydet (her bilgisayarda ek ayarsız açılır)"));
    HMENU ups = NULL;
    if (UpsBusy()) AppendMenuW(m, MF_STRING, M_UPS_STOP, TR(L"4K'ya yükseltmeyi durdur"));
    else if (!x->isPl && IsVideoExt(x->path) && n == 1) {
        ups = CreatePopupMenu();
        AppendMenuW(ups, MF_STRING, M_UPS_FAST, TR(L"Hızlı (oyun, çizgi film, ekran kaydı için iyi)"));
        AppendMenuW(ups, MF_STRING | (((x->w && x->h) ? (x->w < x->h ? x->w : x->h) : 0) > 720 ? MF_GRAYED : 0), M_UPS_BEST, ((x->w && x->h) ? (x->w < x->h ? x->w : x->h) : 0) > 720 ? TR(L"En iyi kalite (yalnızca 720p ve altı videolar için; bu video için çok yavaş olur)") : TR(L"En iyi kalite (gerçek çekimler için, çok yavaş)"));
        AppendMenuW(conv, MF_POPUP, (UINT_PTR)ups, TR(L"4K'ya yükselt (yapay zeka)"));
    }
    if (!x->isPl && IsVideoExt(x->path)) AppendMenuW(conv, MF_STRING, M_SHRINK, n > 1 ? TR(L"Seçilenleri küçült (daha az yer kaplasın)") : TR(L"Dosyayı küçült (daha az yer kaplasın)"));
    if (!x->isPl && IsVideoExt(x->path) && n == 1) AppendMenuW(conv, MF_STRING, M_PRO, TR(L"Profesyonel editörde aç (Shotcut)"));
    if (GetMenuItemCount(conv) > 0) AppendMenuW(m, MF_POPUP, (UINT_PTR)conv, TR(L"Dönüştür ve paylaş")); else DestroyMenu(conv);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    wchar_t parent[MAX_PATH]; lstrcpynW(parent, x->path, MAX_PATH); { wchar_t *bs = wcsrchr(parent, L'\\'); if (bs) *bs = 0; }
    AddTargets(sub, x->isPl ? x->path : parent);
    AppendMenuW(m, MF_POPUP, (UINT_PTR)sub, x->isPl ? (n > 1 ? TR(L"Seçilenleri tek listede birleştir") : TR(L"Başka listeyle birleştir"))
                                                 : (n > 1 ? TR(L"Seçilenleri listeye taşı") : TR(L"Oynatma listesine taşı")));
    AppendMenuW(m, MF_STRING | (n == 1 && !(x->isPl && x->ext) ? 0 : MF_GRAYED), x->isPl ? M_RENAME : M_RENFILE, TR(L"Yeniden adlandır...\tF2"));
    HMENU ord = CreatePopupMenu(), th = CreatePopupMenu();
    {
        UINT g = L_search[0] ? MF_GRAYED : 0;
        AppendMenuW(ord, MF_STRING | g, M_UP, TR(L"Yukarı taşı\tAlt+↑"));
        AppendMenuW(ord, MF_STRING | g, M_DOWN, TR(L"Aşağı taşı\tAlt+↓"));
        AppendMenuW(ord, MF_STRING | g, M_TOP, TR(L"En üste taşı"));
        AppendMenuW(ord, MF_STRING | g, M_BOTTOM, TR(L"En alta taşı"));
        AppendMenuW(m, MF_POPUP, (UINT_PTR)ord, TR(L"Sırasını değiştir"));
    }
    if (n == 1 && x->isPl) {
        wchar_t cv[MAX_PATH]; CoverPath(x->path, cv);
        AppendMenuW(th, MF_STRING, M_COVER_IMG, TR(L"Bilgisayardan resim seç..."));
        AppendMenuW(th, MF_STRING | (FileExists(cv) ? 0 : MF_GRAYED), M_COVER_RESET, TR(L"Varsayılan kapağa dön"));
        AppendMenuW(m, MF_POPUP, (UINT_PTR)th, TR(L"Liste kapağını değiştir"));
        AppendMenuW(m, MF_STRING, M_DL_HERE, TR(L"Panodaki bağlantıyı bu listeye indir"));
    } else if (n == 1 && !IsAudioExt(x->path)) {
        AppendMenuW(th, MF_STRING, M_THUMB_IMG, TR(L"Bilgisayardan resim seç..."));
        AppendMenuW(th, MF_STRING, M_THUMB_FRAME, TR(L"Videonun bir anından seç..."));
        if (L_inPl) AppendMenuW(th, MF_STRING, M_COVER_FROM, TR(L"Bu resmi liste kapağı yap"));
        AppendMenuW(th, MF_STRING | (MetaHasCustomThumb(x->path) ? 0 : MF_GRAYED), M_THUMB_RESET, TR(L"Varsayılan küçük resme dön"));
        AppendMenuW(m, MF_POPUP, (UINT_PTR)th, TR(L"Küçük resmi değiştir"));
    } else DestroyMenu(th);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_SHOW, TR(L"Klasörde göster"));
    if (x->isPl) AppendMenuW(m, MF_STRING, M_OPENDIR2, TR(L"Klasörünü aç"));
    if (!x->isPl && x->url[0]) {
        HMENU link = CreatePopupMenu();
        AppendMenuW(link, MF_STRING, M_OPENURL, TR(L"Bağlantıyı tarayıcıda aç"));
        AppendMenuW(link, MF_STRING, M_COPYURL, TR(L"Bağlantı adresini kopyala"));
        AppendMenuW(m, MF_POPUP, (UINT_PTR)link, TR(L"İndirildiği sayfa"));
    }
    AppendMenuW(m, MF_STRING, M_DETAILS, TR(L"Detayları göster"));
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, M_DELETE, n > 1 ? TR(L"Seçilenleri sil") : TR(L"Sil..."));
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, NULL);
    wchar_t target[MAX_PATH] = L"";
    BOOL hasT = (cmd >= M_MOVE_BASE) && TargetFromCmd(sub, cmd, target);
    DestroyMenu(m);
    if (revision != libraryRevision) return;
    switch (cmd) {
    case 0: return;
    case M_ENTER: EnterPl(e); return;
    case M_PLAY: if (x->isPl) PlayPlaylistDir(x->path, x->name, FALSE); else PlayFrom(e, FALSE, FALSE); return;
    case M_PLAYTAB: Activate(row, TRUE); return;
    case M_PLAYSEL: PlayFrom(e, TRUE, FALSE); return;
    case M_DETAILS: ShowDetails(e); return;
    case M_EDIT: {
        SetCursor(LoadCursor(NULL, IDC_WAIT));
        for (int k = 0; k < n; k++) if (!E[ents[k]].isPl && IsVideoExt(E[ents[k]].path)) EdAddFile(E[ents[k]].path);
        ShowSectionExt(2);
        return;
    }
    case M_UPS_FAST: case M_UPS_BEST: { wchar_t pth[MAX_PATH]; lstrcpynW(pth, x->path, MAX_PATH); UpsStart(pth, cmd == M_UPS_BEST); return; }
    case M_UPS_STOP: UpsCancel(); return;
    case M_PRO: if (n >= 1 && !E[ents[0]].isPl) { wchar_t pth[MAX_PATH]; lstrcpynW(pth, E[ents[0]].path, MAX_PATH); ProOpen(pth); } return;
    case M_SHARE: {
        int c = 0;
        for (int k = 0; k < n; k++) if (!E[ents[k]].isPl && IsVideoExt(E[ents[k]].path)) { ShrinkAdd(E[ents[k]].path, 3); c++; }
        if (c) SetStatusText(TR(L"Paylaşım kopyası hazırlanıyor (H.264 MP4)... Bitince dosya klasörde gösterilir ve panoya kopyalanır."));
        return;
    }
    case M_SHRINK: {
        wchar_t (*list)[MAX_PATH] = calloc(n, sizeof(*list)); if (!list) return; int c = 0;
        for (int k = 0; k < n; k++) if (!E[ents[k]].isPl && IsVideoExt(E[ents[k]].path)) lstrcpynW(list[c++], E[ents[k]].path, MAX_PATH);
        StartShrink(list, c);
        return;
    }
    case M_SHOW: ShowInFolder(x->path); return;
    case M_OPENDIR2: if (DirExists(x->path)) { wchar_t q[MAX_PATH + 4]; wsprintfW(q, L"\"%s\"", x->path); ExplorerOpen(q); } return;
    case M_COPYURL: SetClipboardTextW(x->url); SetStatusText(TR(L"Bağlantı panoya kopyalandı.")); return;
    case M_OPENURL: if (UrlOk(x->url)) ShellExecuteW(g_hwnd, L"open", x->url, NULL, NULL, SW_SHOWNORMAL); return;
    case M_RENAME: RenamePl(e); return;
    case M_RENFILE: RenameFileEnt(e); return;
    case M_UP: case M_DOWN: case M_TOP: case M_BOTTOM: MoveSel(cmd); return;
    case M_THUMB_IMG: { wchar_t pth[MAX_PATH]; lstrcpynW(pth, x->path, MAX_PATH); ThumbFromImage(pth); return; }
    case M_THUMB_FRAME: { wchar_t pth[MAX_PATH]; lstrcpynW(pth, x->path, MAX_PATH); ThumbFromFrame(pth, x->dur); return; }
    case M_THUMB_RESET:
        if (MetaResetThumb(x->path)) { LibInvalidate(); SetStatusText(TR(L"Küçük resim varsayılana döndü.")); }
        else Msg(NULL, TR(L"Bazı öğeler silinemedi."), MB_ICONWARNING);
        return;
    case M_COVER_IMG: { wchar_t pth[MAX_PATH]; lstrcpynW(pth, x->path, MAX_PATH); CoverFromImage(pth); return; }
    case M_COVER_RESET: CoverReset(x->path); return;
    case M_COVER_FROM: CoverFromVideo(L_plPath, x->path); return;
    case M_DL_HERE: { wchar_t pth[MAX_PATH]; lstrcpynW(pth, x->path, MAX_PATH); DlPasteTo(pth); return; }
    case M_DELETE: DeleteEnts(ents, n); return;
    case M_NEWLIST: { wchar_t d[MAX_PATH]; if (NewListDir(x->isPl ? x->name : TR(L"Yeni liste"), d) && revision == libraryRevision) MoveEntsTo(ents, n, d); return; }
    }
    if (hasT) MoveEntsTo(ents, n, target);
}
static void SortMenu(void) {
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < NSORT; i++) { if (i == SORT_MAN) AppendMenuW(m, MF_SEPARATOR, 0, NULL); AppendMenuW(m, MF_STRING | (L_sort == i ? MF_CHECKED : 0), M_SORT0 + i, TR(SORTNAMES[i])); }
    RECT br; GetWindowRect(L_sortBtn, &br);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, br.right, br.bottom, 0, g_hwnd, NULL);
    DestroyMenu(m);
    if (cmd >= M_SORT0 && cmd < M_SORT0 + NSORT) {
        L_sort = cmd - M_SORT0;
        SaveSettingInt(L"KitaplikSirala", L_sort);
        SetSortLabel();
        LibRefresh();
    }
}

// ---------- liste kutusu: tıklama bölgeleri ----------
// iş satırındaki düğmeler: sağdan [İPTAL/KALDIR] [DURAKLAT/DEVAM/TEKRAR]
static void JobBtnRects(RECT *row, RECT *b1, RECT *b2) {
    int cy = (row->top + row->bottom) / 2;
    b2->right = row->right - S(14); b2->left = b2->right - S(86); b2->top = cy - S(15); b2->bottom = cy + S(15);
    b1->right = b2->left - S(8); b1->left = b1->right - S(118); b1->top = b2->top; b1->bottom = b2->bottom;
}
// ---------- sürükle-bırak: sırayı değiştir ya da videoları bir oynatma listesinin üstüne bırakıp taşı ----------
static void DragTrack(HWND h, POINT pt, BOOL plDrag) {
    RECT cr; GetClientRect(h, &cr);
    int oldRow = L_dropRow, oldOn = L_dropOn;
    L_dropRow = -1; L_dropOn = -1;
    if (pt.x >= -S(40) && pt.x <= cr.right + S(40) && nR > 0) {
        int y = pt.y < 0 ? 0 : pt.y >= cr.bottom ? cr.bottom - 1 : pt.y;
        DWORD r = (DWORD)SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(S(10), y));
        int idx = LOWORD(r);
        if (idx >= nR) idx = nR - 1;
        RECT ir = {0}; SendMessageW(h, LB_GETITEMRECT, idx, (LPARAM)&ir);
        int hgt = ir.bottom - ir.top;
        if (HIWORD(r) && y > ir.bottom) { if (!L_search[0]) L_dropRow = nR; }   // son satırın altı
        else if (!plDrag && R[idx].type == 1 && E[R[idx].idx].isPl && !SendMessageW(h, LB_GETSEL, idx, 0)
                 && y > ir.top + hgt / 4 && y < ir.bottom - hgt / 4) L_dropOn = idx;
        else if (!L_search[0]) L_dropRow = y < ir.top + hgt / 2 ? idx : idx + 1;
        int first = 0; while (first < nR && R[first].type != 1) first++;
        if (L_dropRow >= 0 && L_dropRow < first) L_dropRow = first;
    }
    SetCursor(LoadCursor(NULL, L_dropOn >= 0 ? IDC_HAND : L_dropRow >= 0 ? IDC_SIZENS : IDC_NO));
    if (oldRow != L_dropRow || oldOn != L_dropOn) InvalidateRect(h, NULL, FALSE);
}
static void DragLoop(HWND h) {
    int ents[4096], n = SelEnts(ents, 4096);
    if (!n) return;
    BOOL plDrag = FALSE; for (int i = 0; i < n; i++) if (E[ents[i]].isPl) plDrag = TRUE;
    unsigned revision = libraryRevision;
    L_dragging = TRUE; L_dropRow = L_dropOn = -1;
    SetCapture(h);
    SetTimer(h, 77, 50, NULL);
    BOOL drop = FALSE;
    MSG msg;
    for (;;) {
        if (!GetMessageW(&msg, NULL, 0, 0)) { PostQuitMessage((int)msg.wParam); break; }
        if (GetCapture() != h) break;
        if (msg.message == WM_MOUSEMOVE || (msg.message == WM_TIMER && msg.hwnd == h && msg.wParam == 77)) {
            POINT pt; GetCursorPos(&pt); ScreenToClient(h, &pt);
            RECT cr; GetClientRect(h, &cr);
            if (msg.message == WM_TIMER) {   // kenara yaklaşınca kaydır
                int top = (int)SendMessageW(h, LB_GETTOPINDEX, 0, 0);
                if (pt.y < S(16) && top > 0) SendMessageW(h, LB_SETTOPINDEX, top - 1, 0);
                else if (pt.y > cr.bottom - S(16)) SendMessageW(h, LB_SETTOPINDEX, top + 1, 0);
            }
            DragTrack(h, pt, plDrag);
            continue;
        }
        if (msg.message == WM_LBUTTONUP) { drop = TRUE; break; }
        if (msg.message == WM_RBUTTONDOWN || (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE)) break;
        if (msg.message == WM_KEYDOWN || msg.message == WM_KEYUP || msg.message == WM_CHAR) continue;
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    KillTimer(h, 77);
    if (GetCapture() == h) ReleaseCapture();
    int row = L_dropRow, on = L_dropOn;
    L_dragging = FALSE; L_dropRow = L_dropOn = -1;
    InvalidateRect(h, NULL, FALSE);
    if (!drop || revision != libraryRevision) return;
    if (on >= 0 && on < nR && R[on].type == 1 && E[R[on].idx].isPl) {
        wchar_t target[MAX_PATH]; lstrcpynW(target, E[R[on].idx].path, MAX_PATH);
        MoveEntsTo(ents, n, target);
    } else if (row >= 0) ReorderTo(ents, n, row);
}
static LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN) {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        DWORD r = (DWORD)SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(x, y));
        int idx = LOWORD(r);
        if (!HIWORD(r) && idx < nR) {
            RECT ir = {0}; if (SendMessageW(h, LB_GETITEMRECT, idx, (LPARAM)&ir) == LB_ERR) return 0;
            POINT pt = { x, y };
            if (R[idx].type == 0) {
                int j = R[idx].idx;
                RECT b1, b2; JobBtnRects(&ir, &b1, &b2);
                if (m == WM_LBUTTONDOWN && PtInRect(&b2, pt)) { DlCancel(j); return 0; }
                if (m == WM_LBUTTONDOWN && PtInRect(&b1, pt)) {
                    int st = g_jobs[j]->state;
                    if (st == 1 || st == 0) DlPause(j); else DlResume(j);
                    return 0;
                }
                return 0;
            }
            // oynatma listesi satırının sağındaki ok: tek tıkla listeyi aç
            if (m == WM_LBUTTONDOWN && R[idx].type == 1 && E[R[idx].idx].isPl && x >= ir.right - S(96) && x <= ir.right - S(46)
                && !(GetKeyState(VK_CONTROL) < 0) && !(GetKeyState(VK_SHIFT) < 0)) {
                SendMessageW(h, LB_SETSEL, FALSE, -1); SendMessageW(h, LB_SETSEL, TRUE, idx);
                EnterPl(R[idx].idx);
                return 0;
            }
            if (m == WM_RBUTTONDOWN || x > ir.right - S(46)) {
                if (!SendMessageW(h, LB_GETSEL, idx, 0)) { SendMessageW(h, LB_SETSEL, FALSE, -1); SendMessageW(h, LB_SETSEL, TRUE, idx); }
                SendMessageW(h, LB_SETCARETINDEX, idx, FALSE);
                ClientToScreen(h, &pt);
                ItemMenu(idx, pt);
                return 0;
            }
            // düz tıklama: seç; fare basılıyken sürüklenirse sırayı değiştir / listeye taşı
            if (m == WM_LBUTTONDOWN && R[idx].type == 1 && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_SHIFT) >= 0) {
                BOOL wasSel = SendMessageW(h, LB_GETSEL, idx, 0) > 0;
                if (!wasSel) { SendMessageW(h, LB_SETSEL, FALSE, -1); SendMessageW(h, LB_SETSEL, TRUE, idx); }
                SendMessageW(h, LB_SETCARETINDEX, idx, FALSE);
                SetFocus(h);
                POINT sp = pt; ClientToScreen(h, &sp);
                if (!L_embed && DragDetect(h, sp)) DragLoop(h);
                else if (wasSel) { SendMessageW(h, LB_SETSEL, FALSE, -1); SendMessageW(h, LB_SETSEL, TRUE, idx); SendMessageW(h, LB_SETCARETINDEX, idx, FALSE); }
                return 0;
            }
        }
    } else if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT) {
        POINT pt; GetCursorPos(&pt); ScreenToClient(h, &pt);
        DWORD r = (DWORD)SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
        int idx = LOWORD(r);
        if (!HIWORD(r) && idx < nR) {
            RECT ir = {0}; if (SendMessageW(h, LB_GETITEMRECT, idx, (LPARAM)&ir) == LB_ERR) return 0;
            BOOL hot = (pt.x > ir.right - S(46)) || (R[idx].type == 1 && E[R[idx].idx].isPl && pt.x >= ir.right - S(96));
            if (R[idx].type == 0) { RECT b1, b2; JobBtnRects(&ir, &b1, &b2); hot = PtInRect(&b1, pt) || PtInRect(&b2, pt); }
            if (hot) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
        }
    } else if (m == WM_LBUTTONDBLCLK) {
        int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
        DWORD r = (DWORD)SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(x, y));
        if (!HIWORD(r)) { Activate(LOWORD(r), (w & MK_CONTROL) != 0); return 0; }
    } else if (m == WM_MBUTTONUP) {   // tarayıcıdaki gibi: orta tuş yeni sekmede açar
        DWORD r = (DWORD)SendMessageW(h, LB_ITEMFROMPOINT, 0, MAKELPARAM(GET_X_LPARAM(l), GET_Y_LPARAM(l)));
        if (!HIWORD(r)) { Activate(LOWORD(r), TRUE); return 0; }
    }
    return CallWindowProcW(L_oldProc, h, m, w, l);
}

// ---------- çizim ----------
static void DrawThumb(HDC dc, RECT *tr, Meta *m, const wchar_t *path) {
    HBITMAP hb = m ? MetaThumb(m) : NULL;
    if (hb) {
        HDC md = CreateCompatibleDC(dc);
        HGDIOBJ o = SelectObject(md, hb);
        BITMAP bm; GetObject(hb, sizeof(bm), &bm);
        SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, NULL);
        StretchBlt(dc, tr->left, tr->top, tr->right - tr->left, tr->bottom - tr->top, md, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
        SelectObject(md, o); DeleteDC(md);
    } else {
        FillRectC(dc, tr, C_PANEL2);
        DrawGlyph(dc, tr, IsAudioExt(path) ? 0xE8D6 : 0xE714, C_GRAY, g_fIconBig);
    }
}
static void Badge(HDC dc, RECT *tr, const wchar_t *t) {
    SelectObject(dc, g_fTiny);
    SIZE sz; GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
    RECT b = { tr->right - sz.cx - S(10), tr->bottom - S(17), tr->right - S(3), tr->bottom - S(3) };
    FillRound(dc, &b, RGB(0, 0, 0), S(4));
    SetTextColor(dc, RGB(240, 240, 240));
    DrawTextW(dc, t, -1, &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}
static void SmallBtn(HDC dc, RECT *r, wchar_t icon, const wchar_t *t, BOOL accent) {
    FillRound(dc, r, accent ? C_GREEN : C_PANEL2, S(6));
    SelectObject(dc, g_fSmall);
    SIZE sz; GetTextExtentPoint32W(dc, t, (int)wcslen(t), &sz);
    int tw = S(14) + S(6) + sz.cx, x = r->left + ((r->right - r->left) - tw) / 2;
    RECT ir = { x, r->top, x + S(14), r->bottom }; DrawGlyph(dc, &ir, icon, C_WHITE, g_fIcon);
    RECT tr = { x + S(20), r->top, r->right, r->bottom }; SelectObject(dc, g_fSmall); SetTextColor(dc, C_WHITE);
    DrawTextW(dc, t, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}
static void DrawRow(DRAWITEMSTRUCT *d) {
    HDC dc = d->hDC;
    RECT rc = d->rcItem;
    int i = (int)d->itemID;
    SetBkMode(dc, TRANSPARENT);
    if (nR == 0) {
        FillRectC(dc, &rc, C_ROW);
        const wchar_t *msg = L_search[0] ? TR(L"Aramaya uyan bir şey yok.") :
            L_inPl ? TR(L"Bu listede video yok.") :
            L_tab == T_REC ? TR(L"Henüz kayıt yok. Ekran kayıtların burada toplanacak.") :
            L_tab == T_ED ? TR(L"Henüz düzenlenmiş video yok.") :
            TR(L"Burası boş. Tarayıcıdan bir video bağlantısı kopyala ve \"Bağlantıyı yapıştır\"a bas (ya da Ctrl+V).");
        RECT ir = rc; ir.bottom = rc.top + (rc.bottom - rc.top) / 2 + S(4); ir.top = ir.bottom - S(40);
        DrawGlyph(dc, &ir, L_search[0] ? 0xE721 : L_tab == T_REC ? 0xE7C8 : 0xE896, RGB(100, 100, 100), g_fIconBig);
        RECT tr = rc; tr.top = ir.bottom + S(6); tr.bottom = tr.top + S(26);
        SelectObject(dc, g_fNorm); SetTextColor(dc, C_GRAY);
        DrawTextW(dc, msg, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }
    if (i < 0 || i >= nR) return;
    BOOL sel = (d->itemState & ODS_SELECTED) != 0;
    RECT card = rc;
    FillRectC(dc, &card, sel ? C_SELBG : C_ROW);
    if (sel) { RECT bar = card; bar.right = bar.left + S(3); FillRectC(dc, &bar, C_GREEN); }
    RECT tr = { card.left + S(14), card.top + S(8), card.left + S(14) + S(100), card.top + S(8) + S(56) };
    int tx = tr.right + S(16);
    RECT sepl = { tx, card.bottom - 1, card.right - S(12), card.bottom }; if (!sel && i < nR - 1) FillRectC(dc, &sepl, C_SEP);
    RECT title = { tx, card.top + S(13), card.right - S(60), card.top + S(35) };
    RECT sub = { tx, card.top + S(38), card.right - S(60), card.top + S(58) };

    if (R[i].type == 0) {
        Job *j = g_jobs[R[i].idx];
        FillRectC(dc, &tr, C_PANEL2);
        DrawGlyph(dc, &tr, j->state == 3 ? 0xE783 : j->audio ? 0xE8D6 : 0xE896, j->state == 3 ? C_RED : C_GREEN, g_fIconBig);
        RECT b1, b2; JobBtnRects(&card, &b1, &b2);
        title.right = b1.left - S(16); sub.right = title.right;
        SelectObject(dc, g_fNorm); SetTextColor(dc, C_WHITE);
        DrawTextW(dc, j->title[0] ? j->title : j->url, -1, &title, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        RECT pb = { tx, card.top + S(40), title.right, card.top + S(44) };
        FillRound(dc, &pb, C_PANEL2, S(4));
        if (j->pct > 0) { RECT pf = pb; pf.right = pb.left + (pb.right - pb.left) * j->pct / 100; if (pf.right - pf.left < S(4)) pf.right = pf.left + S(4); FillRound(dc, &pf, j->state == 2 ? C_GRAY : C_GREEN, S(4)); }
        RECT inf = { tx, card.top + S(48), title.right, card.top + S(66) };
        SelectObject(dc, g_fTiny); SetTextColor(dc, j->state == 3 ? RGB(240, 120, 120) : C_GRAY);
        const wchar_t *stTxt = j->state == 0 ? TR(L"Sırada bekliyor") : j->state == 2 ? TR(L"Duraklatıldı") : NULL;
        wchar_t line[600];
        if (j->state == 3) wsprintfW(line, TR(L"Hata: %s"), j->err);
        else if (stTxt) wsprintfW(line, L"%s  ·  %%%d", stTxt, j->pct);
        else lstrcpynW(line, j->info[0] ? j->info : TR(L"Başlatılıyor..."), 600);
        DrawTextW(dc, line, -1, &inf, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        BOOL run = (j->state == 1 || j->state == 0);
        SmallBtn(dc, &b1, run ? 0xE769 : j->state == 3 ? 0xE72C : 0xE768, run ? TR(L"Duraklat") : j->state == 3 ? TR(L"Tekrar dene") : TR(L"Devam"), !run);
        SmallBtn(dc, &b2, j->state == 3 ? 0xE74D : 0xE711, j->state == 3 ? TR(L"Kaldır") : TR(L"İptal"), FALSE);
        return;
    }
    Ent *e = &E[R[i].idx];
    if (e->isPl) {
        RECT s2 = tr; OffsetRect(&s2, S(8), -S(4)); s2.right -= S(4);
        RECT s1 = tr; OffsetRect(&s1, S(4), -S(2)); s1.right -= S(2);
        FillRectC(dc, &s2, RGB(64, 64, 64)); FillRectC(dc, &s1, RGB(84, 84, 84));
        if (e->cover) {
            HDC md = CreateCompatibleDC(dc); HGDIOBJ o = SelectObject(md, e->cover);
            BITMAP bm; GetObject(e->cover, sizeof(bm), &bm);
            SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, NULL);
            StretchBlt(dc, tr.left, tr.top, tr.right - tr.left, tr.bottom - tr.top, md, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
            SelectObject(md, o); DeleteDC(md);
        } else {
            Meta *m = e->first[0] ? MetaGet(e->first, FALSE) : NULL;
            DrawThumb(dc, &tr, m, e->first);
        }
        { RECT ov = { tr.right - S(30), tr.top, tr.right, tr.bottom }; FillRectC(dc, &ov, RGB(20, 20, 20)); DrawGlyph(dc, &ov, 0xE8FD, C_WHITE, g_fIcon);
          wchar_t c[16]; wsprintfW(c, L"%d", e->count); RECT cr = ov; cr.top = cr.bottom - S(20); SelectObject(dc, g_fTiny); SetTextColor(dc, C_WHITE); DrawTextW(dc, c, -1, &cr, DT_CENTER | DT_VCENTER | DT_SINGLELINE); }
        SelectObject(dc, g_fNorm); SetTextColor(dc, C_WHITE);
        DrawTextW(dc, e->name, -1, &title, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        wchar_t a[32], b[32], line[320]; FmtSize(e->size, a); FmtTime(e->dur, b);
        if (e->dur > 0) wsprintfW(line, TR(L"Oynatma listesi · %d video · %s · %s"), e->count, b, a); else wsprintfW(line, TR(L"Oynatma listesi · %d video · %s"), e->count, a);
        if (e->ext) wcscat(line, TR(L" · 4K Video Downloader+"));
        SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY);
        DrawTextW(dc, line, -1, &sub, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
        RECT chev = { card.right - S(84), card.top, card.right - S(50), card.bottom };
        DrawGlyph(dc, &chev, 0xE76C, C_GRAY, g_fIcon);
    } else {
        Meta *m = MetaGet(e->path, FALSE);
        DrawThumb(dc, &tr, m, e->path);
        if (e->dur > 0) { wchar_t b[32]; FmtTime(e->dur, b); Badge(dc, &tr, b); }
        SelectObject(dc, g_fNorm); SetTextColor(dc, C_WHITE);
        DrawTextW(dc, e->name, -1, &title, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        wchar_t line[400] = L"", tmp[96];
        FmtSize(e->size, tmp); wcscat(line, tmp);
        const wchar_t *ext = wcsrchr(e->path, L'.');
        if (ext) { wchar_t up[16]; lstrcpynW(up, ext + 1, 16); CharUpperW(up); wcscat(line, L" · "); wcscat(line, up); }
        if (e->h > 0) {
            int hh = e->h, ww = e->w;
            int q = (ww > hh ? hh : ww);
            const wchar_t *lbl = q >= 2160 ? L"4K" : q >= 1440 ? L"2K" : NULL;
            if (lbl) wsprintfW(tmp, L" · %s", lbl); else wsprintfW(tmp, TR(L" · %dp"), q);
            wcscat(line, tmp);
        }
        if (e->fps > 0) { wsprintfW(tmp, TR(L" · %dfps"), (int)(e->fps + 0.5)); wcscat(line, tmp); }
        if (e->vcodec[0]) {
            const wchar_t *cn = !wcsncmp(e->vcodec, L"av1", 3) ? L"AV1" : !wcsncmp(e->vcodec, L"vp9", 3) ? L"VP9" : !wcsncmp(e->vcodec, L"h264", 4) ? L"H.264" : !wcsncmp(e->vcodec, L"hevc", 4) ? L"HEVC" : NULL;
            if (cn) { wcscat(line, L" · "); wcscat(line, cn); }
        }
        if (e->channel[0]) { wcscat(line, L" · "); wcsncat(line, e->channel, 100); }
        SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY);
        DrawTextW(dc, line, -1, &sub, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    RECT dots = { card.right - S(46), card.top, card.right - S(8), card.bottom };
    DrawGlyph(dc, &dots, 0xE712, sel ? C_WHITE : C_GRAY, g_fIcon);
    if (L_dragging) {
        if (L_dropOn == i) { HBRUSH b = CreateSolidBrush(C_GREEN); RECT f = card; FrameRect(dc, &f, b); InflateRect(&f, -1, -1); FrameRect(dc, &f, b); DeleteObject(b); }
        if (L_dropRow == i) { RECT ln = { card.left, card.top, card.right, card.top + S(3) }; FillRectC(dc, &ln, C_GREEN); }
        if (L_dropRow == nR && i == nR - 1) { RECT ln = { card.left, card.bottom - S(3), card.right, card.bottom }; FillRectC(dc, &ln, C_GREEN); }
    }
}
BOOL LibDrawItem(DRAWITEMSTRUCT *d) {
    if (d->CtlID == ID_LIST) { DrawRow(d); return TRUE; }
    return FALSE;
}
BOOL LibMeasure(MEASUREITEMSTRUCT *m) {
    if (m->CtlID == ID_LIST) { m->itemHeight = ROW_H; return TRUE; }
    return FALSE;
}

// ---------- oluşturma / yerleşim / boyama ----------
static LRESULT CALLBACK SearchProc(HWND h, UINT m, WPARAM w, LPARAM l);
static WNDPROC L_oldSearch;
void LibCreate(HWND h) {
    for (int i = 0; i < T_COUNT; i++) { L_f[i] = Btn(h, TR(TABNAMES[i]), ID_F0 + i, 0, 0, 10, 10); BtnStyle(L_f[i], BST_FILTER, FALSE); }
    BtnOn(L_f[L_tab], TRUE);
    L_searchEd = CreateWindowW(L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, h, (HMENU)ID_SEARCH, NULL, NULL);
    SendMessageW(L_searchEd, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
    SendMessageW(L_searchEd, 0x1501, TRUE, (LPARAM)TR(L"Kitaplıkta ara..."));
    L_sort = GetSettingInt(L"KitaplikSirala", 0); if (L_sort < 0 || L_sort >= NSORT) L_sort = 0;
    L_sortBtn = Btn(h, TR(L"Sırala: Eklenme tarihi  ▾"), ID_SORT, 0, 0, 10, 10); BtnStyle(L_sortBtn, BST_DROP, FALSE);
    SetSortLabel();
    L_newPl = Btn(h, TR(L"\uE710  Yeni liste"), ID_NEWPL, 0, 0, 10, 10);
    L_recDir = Btn(h, TR(L"\uE8B7  Kayıt klasörünü değiştir"), ID_RECDIR, 0, 0, 10, 10);
    L_openDir = Btn(h, TR(L"\uE838  Klasörü aç"), ID_OPENDIR, 0, 0, 10, 10);
    L_back = Btn(h, TR(L"\uE72B  Geri"), ID_BACK, 0, 0, 10, 10);
    L_playAll = Btn(h, TR(L"\uE768  Tümünü oynat"), ID_PLAYALL, 0, 0, 10, 10);
    {
        static const wchar_t *ft[T_COUNT] = { L"İndirilen ve kaydedilen her şey", L"Yalnızca videolar", L"Yalnızca ses dosyaları (MP3 vb.)",
            L"Oynatma listeleri (4K Video Downloader+ listeleri dahil)", L"Ekran kayıtları", L"Editörden dışa aktarılan videolar" };
        for (int i = 0; i < T_COUNT; i++) AddTip(L_f[i], TR(ft[i]));
        AddTip(L_searchEd, TR(L"Ada göre ara; yazdıkça liste süzülür"));
        AddTip(L_sortBtn, TR(L"Sıralama ölçütünü seç"));
        AddTip(L_newPl, TR(L"Boş bir oynatma listesi oluştur; videoları sağ tıklayıp listeye ekleyebilirsin"));
        AddTip(L_recDir, TR(L"Ekran kayıtlarının kaydedileceği klasörü değiştir"));
        AddTip(L_openDir, TR(L"Bu bölümün klasörünü Dosya Gezgini'nde aç"));
        AddTip(L_back, TR(L"Oynatma listelerine geri dön (Backspace)"));
        AddTip(L_playAll, TR(L"Listedeki bütün videoları sırayla oynat"));
    }
    L_pickFile = Btn(h, TR(L"Bilgisayardan dosya seç..."), ID_PICKFILE, 0, 0, 10, 10);
    ShowWindow(L_pickFile, SW_HIDE);
    L_lb = CreateWindowW(L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY | LBS_EXTENDEDSEL |
                         LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT, 0, 0, 10, 10, h, (HMENU)ID_LIST, NULL, NULL);
    DarkScroll(L_lb);
    L_oldProc = (WNDPROC)SetWindowLongPtrW(L_lb, GWLP_WNDPROC, (LONG_PTR)ListProc);
    if (!L_embed) AddTip(L_lb, TR(L"Çift tıkla: oynat · Sürükle-bırak: sırayı değiştir ya da listeye taşı · F2: yeniden adlandır · Sağ tık ya da ⋮: küçük resim, sil, listeye ekle, editörde aç"));

    (void)SearchProc; (void)L_oldSearch;
}
static void UpdateHeaderCtls(void) {
    if (!L_embed) DlViewChanged();
    BOOL vis = IsWindowVisible(L_lb);
    int show = vis ? SW_SHOW : SW_HIDE;
    ShowWindow(L_back, L_inPl ? show : SW_HIDE);
    ShowWindow(L_playAll, show);
    ShowWindow(L_newPl, (!L_embed && !L_inPl && (L_tab == T_PL || L_tab == T_ALL)) ? show : SW_HIDE);
    ShowWindow(L_recDir, (!L_embed && !L_inPl && L_tab == T_REC) ? show : SW_HIDE);
    ShowWindow(L_openDir, show);
    ShowWindow(L_pickFile, L_embed ? show : SW_HIDE);
    for (int i = 0; i < T_COUNT; i++) EnableWindow(L_f[i], TRUE);
}
void LibLayout(int w, int h) {
    L_w = w;
    int y = L_Y(126);
    int x = S(18);
    for (int i = 0; i < T_COUNT; i++) { int bw = BtnFitWidth(L_f[i]); MoveWindow(L_f[i], x, y, bw, S(37), TRUE); x += bw; }
    int xr = w - S(24);
    int sbw = BtnFitWidth(L_sortBtn);
    MoveWindow(L_sortBtn, xr - sbw, y + S(2), sbw, S(34), TRUE); xr -= sbw + S(12);
    int sw = xr - x - S(16); if (sw > S(300)) sw = S(300); if (sw < S(120)) sw = S(120);
    MoveWindow(L_searchEd, xr - sw + S(36), y + S(10), sw - S(46), S(20), TRUE);
    SetRect(&L_searchBox, xr - sw, y + S(3), xr, y + S(35));
    // ikinci satır
    int y2 = L_Y(176);
    xr = w - S(24);
    HWND rb[3] = { L_openDir, L_playAll, L_embed ? L_pickFile : L_newPl };
    for (int i = 0; i < 3; i++) { int bw = BtnFitWidth(rb[i]); MoveWindow(rb[i], xr - bw, y2, bw, S(34), TRUE); xr -= bw + S(8); if (i == 1) L_recX = xr; }
    { int bw = BtnFitWidth(L_recDir); MoveWindow(L_recDir, L_recX - bw, y2, bw, S(34), TRUE); }
    { int bw = BtnFitWidth(L_back); MoveWindow(L_back, S(24), y2, bw, S(34), TRUE); L_backW = bw; }
    int ly = L_Y(224);
    MoveWindow(L_lb, S(24), ly, w - S(48), h - ly - (L_embed ? S(24) : S(44)), TRUE);
    SetRect(&L_area, 0, L_Y(119), w, L_Y(222));
}
void LibPaint(HDC dc, int w, int h) {
    (void)h;
    RECT line = { S(24), L_Y(164), w - S(24), L_Y(165) }; FillRectC(dc, &line, C_SEP);
    if (IsWindowVisible(L_searchEd)) {
        FillRound(dc, &L_searchBox, C_EDIT, S(6));
        RECT ir = { L_searchBox.left + S(8), L_searchBox.top, L_searchBox.left + S(32), L_searchBox.bottom };
        DrawGlyph(dc, &ir, 0xE721, C_GRAY, g_fIcon);
    }
    if (!IsWindowVisible(L_lb)) return;
    // liste çerçevesi
    RECT lr; GetWindowRect(L_lb, &lr); MapWindowPoints(NULL, g_hwnd, (POINT *)&lr, 2);
    InflateRect(&lr, 1, 1); { HBRUSH b = CreateSolidBrush(C_SEP); FrameRect(dc, &lr, b); DeleteObject(b); }
    wchar_t t[600], a[32], b[32];
    FmtSize(L_totSize, a); FmtTime(L_totDur, b);
    int cnt = 0; for (int i = 0; i < nR; i++) if (R[i].type == 1) cnt++;
    int x = L_inPl ? S(24) + L_backW + S(14) : S(24);
    if (L_inPl) { wsprintfW(t, L"%.200s", L_plName); TextAt(dc, x, L_Y(174), t, g_fBig, C_WHITE); }   // sekmenin adı zaten üstte yazıyor
    if (L_totDur > 0) wsprintfW(t, TR(L"%d öğe · %s · %s"), cnt, b, a); else wsprintfW(t, TR(L"%d öğe · %s"), cnt, a);
    if (L_inPl) TextAt(dc, x, L_Y(195), t, g_fTiny, C_GRAY); else TextAt(dc, x, L_Y(184), t, g_fSmall, C_GRAY);
}
void LibShow(BOOL show) {
    int sw = show ? SW_SHOW : SW_HIDE;
    for (int i = 0; i < T_COUNT; i++) ShowWindow(L_f[i], sw);
    ShowWindow(L_searchEd, sw); ShowWindow(L_sortBtn, sw); ShowWindow(L_lb, sw);
    if (!show) { ShowWindow(L_back, SW_HIDE); ShowWindow(L_playAll, SW_HIDE); ShowWindow(L_newPl, SW_HIDE); ShowWindow(L_recDir, SW_HIDE); ShowWindow(L_openDir, SW_HIDE); ShowWindow(L_pickFile, SW_HIDE); }
    else UpdateHeaderCtls();
}

// ---------- oynatıcının içindeki kitaplık sekmesi ----------
// Oynatıcı ayrı bir süreçtir: aynı kitaplık orada da kurulur ama yalnızca okur. Dosya bilgilerini ve küçük resimleri
// ana program üretir; meta.tsv değişince buradaki görünüm yenilenir.
static LRESULT CALLBACK PageProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc0 = BeginPaint(h, &ps);
        RECT c; GetClientRect(h, &c);
        HDC dc = CreateCompatibleDC(dc0); HBITMAP bm = CreateCompatibleBitmap(dc0, c.right, c.bottom);
        HGDIOBJ old = SelectObject(dc, bm);
        FillRect(dc, &c, g_brBg); SetBkMode(dc, TRANSPARENT);
        LibPaint(dc, c.right, c.bottom);
        BitBlt(dc0, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old); DeleteObject(bm); DeleteDC(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SIZE: if (L_lb) { LibLayout(LOWORD(l), HIWORD(l)); InvalidateRect(h, NULL, FALSE); } return 0;
    case WM_MEASUREITEM: if (LibMeasure((MEASUREITEMSTRUCT *)l)) return TRUE; break;
    case WM_DRAWITEM: if (!LibDrawItem((DRAWITEMSTRUCT *)l)) DrawButton((DRAWITEMSTRUCT *)l); return TRUE;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_EDIT); return (LRESULT)g_brEdit;
    case WM_CTLCOLORLISTBOX: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_ROW); return (LRESULT)g_brRow;
    case WM_COMMAND: LibCommand(LOWORD(w), HIWORD(w), (HWND)l); return 0;
    case WM_APP_LIBDIRTY: LibOnDirty(); return 0;
    case WM_TIMER:
        if (w == 11) { KillTimer(h, 11); if (LibIsDirty() && IsWindowVisible(h)) LibRefresh(); }
        else if (w == 12 && IsWindowVisible(h) && MetaReload()) LibOnMeta();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
HWND LibPageCreate(HWND parent) {
    WNDCLASSW wc = { 0 }; wc.lpfnWndProc = PageProc; wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"VDLibPage"; wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassW(&wc);
    HWND h = CreateWindowW(L"VDLibPage", L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 10, 10, parent, NULL, NULL, NULL);
    if (!h) return NULL;
    L_embed = TRUE;
    ApplySettings(); MetaInitReadOnly(); ExtInitFast();
    g_hwnd = h;
    LibCreate(h);
    LibWatchStart();
    SetTimer(h, 12, 2000, NULL);
    return h;
}
void LibPageSave(LibView *v) {
    v->tab = L_tab; v->inPl = L_inPl;
    v->top = (int)SendMessageW(L_lb, LB_GETTOPINDEX, 0, 0);
    lstrcpynW(v->plPath, L_plPath, MAX_PATH); lstrcpynW(v->plName, L_plName, MAX_PATH);
    lstrcpynW(v->search, L_search, 256);
}
void LibPageOpen(const LibView *v) {
    ApplySettings();   // klasörler ana programda değişmiş olabilir
    SetWindowTextW(L_searchEd, v->search);
    L_tab = v->tab; L_inPl = v->inPl;
    lstrcpynW(L_plPath, v->plPath, MAX_PATH); lstrcpynW(L_plName, v->plName, MAX_PATH);
    for (int i = 0; i < T_COUNT; i++) BtnOn(L_f[i], i == L_tab);
    SendMessageW(L_lb, LB_SETSEL, FALSE, -1);
    LibShow(TRUE);
    LibRefresh();
    SendMessageW(L_lb, LB_SETTOPINDEX, v->top, 0);
    SetFocus(L_lb);
}
static LRESULT CALLBACK SearchProc(HWND h, UINT m, WPARAM w, LPARAM l) { return CallWindowProcW(L_oldSearch, h, m, w, l); }

BOOL LibCommand(int id, int code, HWND ctl) {
    (void)ctl;
    if (id >= ID_F0 && id < ID_F0 + T_COUNT) {
        L_tab = id - ID_F0; L_inPl = 0;
        for (int i = 0; i < T_COUNT; i++) BtnOn(L_f[i], i == L_tab);
        SendMessageW(L_lb, LB_SETSEL, FALSE, -1);
        SendMessageW(L_lb, LB_SETTOPINDEX, 0, 0);
        LibRefresh();
        return TRUE;
    }
    switch (id) {
    case ID_SEARCH: if (code == EN_CHANGE) { GetWindowTextW(L_searchEd, L_search, 256); BuildRows(); FillLB(); InvalidateRect(g_hwnd, &L_area, FALSE); } return TRUE;
    case ID_SORT: SortMenu(); return TRUE;
    case ID_BACK: LeavePl(); return TRUE;
    case ID_PLAYALL:
        if (L_inPl) PlayPlaylistDir(L_plPath, L_plName, FALSE);
        else { int first = -1; for (int i = 0; i < nR; i++) if (R[i].type == 1 && !E[R[i].idx].isPl) { first = R[i].idx; break; } if (first >= 0) PlayFrom(first, FALSE, FALSE); else Msg(NULL, TR(L"Bu bölümde oynatılacak video yok."), MB_ICONINFORMATION); }
        return TRUE;
    case ID_NEWPL: { wchar_t d[MAX_PATH]; if (NewListDir(TR(L"Yeni liste"), d)) { L_tab = T_PL; for (int i = 0; i < T_COUNT; i++) BtnOn(L_f[i], i == L_tab); LibRefresh(); } return TRUE; }
    case ID_RECDIR: {
        wchar_t d[MAX_PATH];
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, TR(L"Başka bir klasör seç..."));
        AppendMenuW(m, MF_STRING, 2, TR(L"Varsayılana dön (Videolar\\VideoDownloader\\Kayıtlar)"));
        RECT br; GetWindowRect(L_recDir, &br);
        int c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom, 0, g_hwnd, NULL);
        DestroyMenu(m);
        if (c == 1 && ChooseFolder(NULL, TR(L"Ekran kayıtlarının kaydedileceği klasörü seç:"), d)) { SaveSetting(L"KayitKlasoru", d); ApplySettings(); LibWatchStart(); LibRefresh(); SetStatusText(TR(L"Kayıt klasörü değiştirildi.")); }
        else if (c == 2) { SaveSetting(L"KayitKlasoru", L""); ApplySettings(); LibWatchStart(); LibRefresh(); SetStatusText(TR(L"Kayıt klasörü varsayılana döndü.")); }
        return TRUE;
    }
    case ID_OPENDIR: {
        const wchar_t *d = L_inPl ? L_plPath : L_tab == T_VID ? g_dirV : L_tab == T_AUD ? g_dirA : L_tab == T_PL ? g_dirP : L_tab == T_REC ? g_dirR : L_tab == T_ED ? g_dirE : g_root;
        SHCreateDirectoryExW(NULL, d, NULL);
        ShellExecuteW(g_hwnd, L"open", d, NULL, NULL, SW_SHOWNORMAL);
        return TRUE;
    }
    case ID_PICKFILE: PlayerPickHere(); return TRUE;
    case ID_LIST: return TRUE;
    }
    return FALSE;
}
BOOL LibHandleKey(MSG *msg) {
    if (msg->hwnd != L_lb) return FALSE;
    if (!L_embed && msg->message == WM_SYSKEYDOWN && (msg->wParam == VK_UP || msg->wParam == VK_DOWN)) { MoveSel(msg->wParam == VK_UP ? M_UP : M_DOWN); return TRUE; }
    if (msg->message != WM_KEYDOWN) return FALSE;
    if (L_embed && (msg->wParam == VK_F2 || msg->wParam == VK_DELETE)) return TRUE;
    int caret = (int)SendMessageW(L_lb, LB_GETCARETINDEX, 0, 0);
    switch (msg->wParam) {
    case VK_F2: {
        int e[4096]; int n = SelEnts(e, 4096);
        if (n == 1) { if (E[e[0]].isPl) RenamePl(e[0]); else RenameFileEnt(e[0]); }
        else if (n > 1) Msg(NULL, TR(L"Yeniden adlandırmak için tek bir öğe seç."), MB_ICONINFORMATION);
        return TRUE;
    }
    case VK_RETURN: Activate(caret, GetKeyState(VK_CONTROL) < 0); return TRUE;
    case VK_BACK: LeavePl(); return TRUE;
    case VK_DELETE: { int e[4096]; int n = SelEnts(e, 4096); DeleteEnts(e, n); return TRUE; }
    case VK_APPS: { RECT ir = {0}; if (SendMessageW(L_lb, LB_GETITEMRECT, caret, (LPARAM)&ir) == LB_ERR) return TRUE; POINT pt = { ir.left + S(200), ir.top + S(20) }; ClientToScreen(L_lb, &pt); ItemMenu(caret, pt); return TRUE; }
    case 'A': if (GetKeyState(VK_CONTROL) < 0) { SendMessageW(L_lb, LB_SETSEL, TRUE, -1); return TRUE; } break;
    }
    return FALSE;
}

void LibSelectTab(int t) {
    if (t < 0 || t >= T_COUNT) return;
    L_tab = t; L_inPl = 0;
    for (int i = 0; i < T_COUNT; i++) BtnOn(L_f[i], i == L_tab);
    SendMessageW(L_lb, LB_SETSEL, FALSE, -1);
    LibRefresh();
}

#ifdef VD_TEST
void LibTestFrame(const wchar_t *path) {
    ThumbFromFrame(path, 5);
    TestLog(MetaHasCustomThumb(path) ? "FRAME ok" : "FRAME fail");
}
static int EntByPath(const wchar_t *p) { for (int i = 0; i < nE; i++) if (!lstrcmpiW(E[i].path, p)) return i; return -1; }
void LibTestSort(int v) { if (v >= 0 && v < NSORT) { L_sort = v; SetSortLabel(); LibRefresh(); } TestLog("LIBSORT ok"); }
void LibTestDump(void) {
    char *b = (char *)malloc(16384); if (!b) return;
    int k = snprintf(b, 16384, "LIB sort=%d rows:", L_sort);
    for (int r = 0; r < nR && k < 16000; r++) if (R[r].type == 1) { char *u = ToUtf8(E[R[r].idx].name); if (u) { k += snprintf(b + k, 16384 - k, " [%s]", u); free(u); } }
    TestLog(b); free(b);
}
void LibTestRename(const wchar_t *path, const wchar_t *name) {
    int e = EntByPath(path);
    BOOL ok = e >= 0 && (E[e].isPl ? DoRenamePl(&E[e], name) : DoRenameFile(&E[e], name));
    TestLog(ok ? "LIBREN ok" : "LIBREN fail");
}
void LibTestMove(const wchar_t *path, int row) {
    int e = EntByPath(path);
    if (e < 0) { TestLog("LIBMOVE yok"); return; }
    if (row < 0 || row > nR) row = nR;
    int ents[1] = { e };
    TestLog(ReorderTo(ents, 1, row) ? "LIBMOVE ok" : "LIBMOVE fail");
}
void LibTestTo(const wchar_t *path, const wchar_t *dir) { int e = EntByPath(path); if (e >= 0) MoveEntsTo(&e, 1, dir); TestLog(e >= 0 ? "LIBTO ok" : "LIBTO yok"); }
void LibTestEnter(const wchar_t *path) { int e = EntByPath(path); if (e >= 0 && E[e].isPl) EnterPl(e); TestLog(e >= 0 ? "LIBENTER ok" : "LIBENTER yok"); }
void LibTestOpen(const wchar_t *path) {   // satıra çift tıklamak gibi
    int e = EntByPath(path), row = -1;
    for (int i = 0; e >= 0 && i < nR; i++) if (R[i].type == 1 && R[i].idx == e) row = i;
    Activate(row, FALSE); TestLog(row >= 0 ? "LIBOPEN ok" : "LIBOPEN yok");
}
void LibTestRow(int row) { TestLog("PLIB ok"); Activate(row < 0 ? nR + row : row, FALSE); }   // oynatıcıdaki kitaplık; eksi: sondan
void LibTestCover(const wchar_t *dir, const wchar_t *video) { CoverFromVideo(dir, video); wchar_t cv[MAX_PATH]; CoverPath(dir, cv); TestLog(FileExists(cv) ? "COVER ok" : "COVER fail"); }
#endif
