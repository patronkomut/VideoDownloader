// VideoDownloader - 4K Video Downloader+ kitaplığını içe aktarma
// 4K Video Downloader+'ın veritabanını (SQLite) salt okunur bir kopyadan okur; dosyalara dokunmaz, taşımaz.
// İndirme klasörü kitaplığa "dış kök" olarak eklenir: alt klasörleri oynatma listesi, içindeki dosyalar tekil video olur.
// Bağlantı, kanal ve oynatma listesi sırası meta veritabanına yazılır.
#include "common.h"
#include "sqlite/sqlite3.h"

#define MAXEXT 8
#define MAXPLT 256
static wchar_t g_ext[MAXEXT][MAX_PATH]; static int g_next = 0;
static struct { wchar_t dir[MAX_PATH]; wchar_t title[200]; } g_plt[MAXPLT]; static int g_nplt = 0;
static CRITICAL_SECTION g_kcs; static BOOL g_kinit = FALSE;

int ExtRootCount(void) { return g_next; }
const wchar_t *ExtRoot(int i) { return (i >= 0 && i < g_next) ? g_ext[i] : L""; }
// 4K Video Downloader+'taki gerçek oynatma listesi adı (klasör adları Windows için sadeleştirilmiş olabilir)
BOOL ExtPlaylistTitle(const wchar_t *dir, wchar_t *out, int cap) {
    BOOL ok = FALSE;
    if (!g_kinit) return FALSE;
    EnterCriticalSection(&g_kcs);
    for (int i = 0; i < g_nplt; i++) if (!lstrcmpiW(g_plt[i].dir, dir)) { lstrcpynW(out, g_plt[i].title, cap); ok = TRUE; break; }
    LeaveCriticalSection(&g_kcs);
    return ok;
}
BOOL IsExtPath(const wchar_t *path) {
    for (int i = 0; i < g_next; i++) { size_t n = wcslen(g_ext[i]); if (!_wcsnicmp(path, g_ext[i], n) && (path[n] == L'\\' || !path[n])) return TRUE; }
    return FALSE;
}
static void AddExt(const wchar_t *dir) {
    if (!DirExists(dir) || g_next >= MAXEXT) return;
    if (!lstrcmpiW(dir, g_root) || IsExtPath(dir)) return;
    size_t n = wcslen(g_root); if (!_wcsnicmp(dir, g_root, n) && dir[n] == L'\\') return;   // kendi kitaplığımızın içi değil
    lstrcpynW(g_ext[g_next++], dir, MAX_PATH);
}
static void SaveExt(void) {
    for (int i = 0; i < MAXEXT; i++) { wchar_t k[32]; wsprintfW(k, L"DisKlasor%d", i); SaveSetting(k, i < g_next ? g_ext[i] : L""); }
}
// program açılırken: kayıtlı dış klasörler + varsayılan 4K Video Downloader+ klasörü (anında, veritabanı okunmadan)
void ExtInitFast(void) {
    if (!g_kinit) { InitializeCriticalSection(&g_kcs); g_kinit = TRUE; }
    g_next = 0;
    for (int i = 0; i < MAXEXT; i++) {
        wchar_t k[32], v[MAX_PATH]; wsprintfW(k, L"DisKlasor%d", i);
        GetPrivateProfileStringW(L"Ayarlar", k, L"", v, MAX_PATH, g_ini);
        if (v[0]) AddExt(v);
    }
    wchar_t *vid = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Videos, 0, NULL, &vid))) {
        wchar_t d[MAX_PATH]; PathJoin(d, vid, L"4K Video Downloader+"); AddExt(d); CoTaskMemFree(vid);
    }
}
static wchar_t *W(const unsigned char *s) { return FromUtf8(s ? (const char *)s : ""); }
static void Parent(wchar_t *p) { wchar_t *bs = wcsrchr(p, L'\\'); if (bs) *bs = 0; }
// arka planda: 4K Video Downloader+ veritabanını oku, bağlantı/kanal/sıra bilgilerini aktar
static DWORD WINAPI ImportThread(LPVOID unused) {
    (void)unused;
    VdBackgroundThread(BELOW_NORMAL_PRIORITY_CLASS);
    wchar_t *la = NULL, dir[MAX_PATH], pat[MAX_PATH], best[MAX_PATH] = L"";
    if (FAILED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) return 0;
    int length = _snwprintf(dir, MAX_PATH, L"%ls\\4kdownload.com\\4K Video Downloader+\\4K Video Downloader+", la);
    CoTaskMemFree(la);
    if (length <= 0 || length + 10 >= MAX_PATH) return 0;
    PathJoin(pat, dir, L"*.sqlite");
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); FILETIME newest = { 0 };
    if (h == INVALID_HANDLE_VALUE) return 0;
    do { if (wcslen(dir) + wcslen(fd.cFileName) + 6 <= MAX_PATH && CompareFileTime(&fd.ftLastWriteTime, &newest) > 0) { newest = fd.ftLastWriteTime; PathJoin(best, dir, fd.cFileName); } } while (FindNextFileW(h, &fd));
    FindClose(h);
    if (!best[0]) return 0;
    // 4K Video Downloader+ açıkken de güvenle okumak için kopyasını al (WAL dosyasıyla birlikte)
    wchar_t tmp[MAX_PATH], cp[MAX_PATH], wal[MAX_PATH], cpw[MAX_PATH];
    DWORD len = GetTempPathW(MAX_PATH, tmp);
    if (!len || len >= MAX_PATH - 20 || !GetTempFileNameW(tmp, L"vd4", 0, cp)) return 0;
    wsprintfW(cpw, L"%s-wal", cp); wsprintfW(wal, L"%s-wal", best);
    if (!CopyFileW(best, cp, FALSE) || (FileExists(wal) && !CopyFileW(wal, cpw, TRUE))) {
        DeleteFileW(cp); return 0;
    }
    char *ucp = ToUtf8(cp);
    sqlite3 *db = NULL;
    if (!ucp || sqlite3_open_v2(ucp, &db, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) {
        free(ucp); if (db) sqlite3_close(db); DeleteFileW(cp); DeleteFileW(cpw); return 0;
    }
    free(ucp);
    const char *q =
        "SELECT d.filename, m.item_index,"
        " (SELECT url FROM url_description u WHERE u.media_item_description_id=m.id ORDER BY u.type LIMIT 1),"
        " (SELECT value FROM media_item_metadata x WHERE x.download_item_id=d.id AND x.type=0 LIMIT 1),"
        " (SELECT value FROM media_item_metadata x WHERE x.download_item_id=d.id AND x.type=3 LIMIT 1)"
        " FROM download_item d JOIN media_item_description m ON m.download_item_id=d.id";
    sqlite3_stmt *st = NULL;
    int n = 0;
    if (sqlite3_prepare_v2(db, q, -1, &st, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            wchar_t *fn = W(sqlite3_column_text(st, 0)), *url = W(sqlite3_column_text(st, 2)), *ch = W(sqlite3_column_text(st, 3)), *pl = W(sqlite3_column_text(st, 4));
            int idx = sqlite3_column_int(st, 1);
            if (fn && pl && url && ch && fn[0] && wcslen(fn) < MAX_PATH && FileExists(fn)) {
                MetaSetSource(fn, url, ch);
                wchar_t folder[MAX_PATH]; lstrcpynW(folder, fn, MAX_PATH); Parent(folder);
                if (pl[0]) {
                    MetaSetOrder(fn, idx > 0 ? idx : 0);
                    EnterCriticalSection(&g_kcs);
                    int found = 0; for (int i = 0; i < g_nplt; i++) if (!lstrcmpiW(g_plt[i].dir, folder)) found = 1;
                    if (!found && g_nplt < MAXPLT) { lstrcpynW(g_plt[g_nplt].dir, folder, MAX_PATH); lstrcpynW(g_plt[g_nplt].title, pl, 200); g_nplt++; }
                    LeaveCriticalSection(&g_kcs);
                    Parent(folder);   // listenin bir üstü kök klasördür
                }
                if (!IsExtPath(folder) && g_next < MAXEXT) { wchar_t *copy = _wcsdup(folder); if (copy && !PostMessageW(g_hwnd, WM_APP_EXTROOT, 0, (LPARAM)copy)) free(copy); }
                n++;
            }
            free(fn); free(url); free(ch); free(pl);
        }
        sqlite3_finalize(st);
    }
    sqlite3_close(db);
    DeleteFileW(cp); DeleteFileW(cpw);
    MetaSaveNow(); MetaKick();
    PostMessageW(g_hwnd, WM_APP_EXTROOT, 1, n);
    return 0;
}
void ExtImportAsync(void) { HANDLE t = CreateThread(NULL, 0, ImportThread, NULL, 0, NULL); if (t) CloseHandle(t); }
// ana iş parçacığında: yeni kök ekle
void ExtOnMessage(WPARAM w, LPARAM l) {
    if (w == 0) { wchar_t *d = (wchar_t *)l; int before = g_next; AddExt(d); free(d); if (g_next != before) { SaveExt(); LibRefresh(); } }
    else { SaveExt(); LibRefresh(); LibWatchStart(); }
}
