#include "common.h"
// ---------- elle sıralama: <kök>\.vd\sira.tsv satırları "görünüm<TAB>sıra<TAB>yol" ----------
// Her görünümün (Tümü, Video, Oynatma listeleri... ve liste içi) kendi sırası vardır. Sıra verilmemiş yeni
// öğeler sekmelerde en üstte (yeni indirilen önde), liste içinde en sonda görünür.
typedef struct { wchar_t *key; int order; } OrdItem;
static OrdItem *O = NULL; static int nO = 0, capO = 0, *O_idx = NULL, O_cap = 0; static BOOL O_loaded = FALSE;
static BOOL O_failed = FALSE;
static unsigned OrdHash(const wchar_t *k) { unsigned h = 2166136261u; for (; *k; k++) h = (h ^ (unsigned)*k) * 16777619u; return h; }
static void OrdKey(const wchar_t *view, const wchar_t *path, wchar_t *out) {
    _snwprintf(out, MAX_PATH + 15, L"%ls\t%ls", view, path); out[MAX_PATH + 15] = 0;
    CharLowerBuffW(out, (DWORD)wcslen(out));
}
static void OrdReindex(void) {
    int cap = 64; while (cap < nO * 2 + 16) cap *= 2;
    int *idx = (int *)malloc(sizeof(int) * cap);
    if (!idx) { free(O_idx); O_idx = NULL; O_cap = 0; O_failed = TRUE; return; }
    free(O_idx); O_idx = idx; O_cap = cap;
    for (int i = 0; i < cap; i++) O_idx[i] = -1;
    for (int i = 0; i < nO; i++) { unsigned k = OrdHash(O[i].key) & (cap - 1); while (O_idx[k] >= 0) k = (k + 1) & (cap - 1); O_idx[k] = i; }
}
static int OrdFind(const wchar_t *key) {
    if (!O_cap) return -1;
    unsigned k = OrdHash(key) & (O_cap - 1);
    while (O_idx[k] >= 0) { if (!wcscmp(O[O_idx[k]].key, key)) return O_idx[k]; k = (k + 1) & (O_cap - 1); }
    return -1;
}
static void OrdPut(const wchar_t *key, int order) {
    if (O_failed) return;
    int i = OrdFind(key);
    if (i >= 0) { O[i].order = order; return; }
    if (nO == capO) { int c = capO ? capO * 2 : 256; OrdItem *n = realloc(O, sizeof(OrdItem) * c); if (!n) { O_failed = TRUE; return; } O = n; capO = c; }
    wchar_t *k = _wcsdup(key); if (!k) { O_failed = TRUE; return; }
    O[nO].key = k; O[nO].order = order; nO++;
    if (nO * 2 + 16 > O_cap) OrdReindex();
    else { unsigned h = OrdHash(k) & (O_cap - 1); while (O_idx[h] >= 0) h = (h + 1) & (O_cap - 1); O_idx[h] = nO - 1; }
}
static void OrdFile(wchar_t *out) { PathJoin(out, g_root, L".vd\\sira.tsv"); }
static void OrdLoad(void) {
    if (O_loaded) return;
    O_loaded = TRUE;
    wchar_t f[MAX_PATH]; OrdFile(f);
    char *buf = ReadTextFile(f, 32u << 20);
    if (!buf) { O_failed = FileExists(f); OrdReindex(); return; }
    char *line = buf;
    while (*line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        char *t1 = strchr(line, '\t'), *t2 = t1 ? strchr(t1 + 1, '\t') : NULL;
        if (t1 && t2) {
            *t1 = 0; *t2 = 0;
            int ord = atoi(t1 + 1);
            wchar_t *view = FromUtf8(line), *path = FromUtf8(t2 + 1);
            if (view && path && ord > 0 && wcslen(view) < 8 && wcslen(path) < MAX_PATH) { wchar_t key[MAX_PATH + 16]; OrdKey(view, path, key); OrdPut(key, ord); }
            else O_failed = TRUE;
            free(view); free(path);
        } else O_failed = TRUE;
        if (!nl) break;
        line = nl + 1;
    }
    free(buf);
    OrdReindex();
}
// oynatıcı süreci: ana programın sonradan kaydettiği sırayı yeniden oku
void OrdReload(void) {
    for (int i = 0; i < nO; i++) free(O[i].key);
    nO = 0; O_loaded = O_failed = FALSE;
    OrdReindex();
}
static BOOL OrdSave(void) {
    if (O_failed) return FALSE;
    wchar_t f[MAX_PATH], tmp[MAX_PATH], dir[MAX_PATH]; OrdFile(f);
    PathJoin(dir, g_root, L".vd"); SHCreateDirectoryExW(NULL, dir, NULL);
    if (!GetTempFileNameW(dir, L"vdo", 0, tmp)) return FALSE;
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { DeleteFileW(tmp); return FALSE; }
    BOOL ok = TRUE;
    for (int i = 0; ok && i < nO; i++) {
        if (O[i].order <= 0) continue;
        wchar_t *tab = wcschr(O[i].key, L'\t'); if (!tab) { ok = FALSE; break; }
        *tab = 0; char *v = ToUtf8(O[i].key), *p = ToUtf8(tab + 1); *tab = L'\t';
        if (v && p) { char ln[32]; int n = snprintf(ln, sizeof ln, "\t%d\t", O[i].order);
            ok = WriteBytes(h, v, (DWORD)strlen(v)) && WriteBytes(h, ln, (DWORD)n) && WriteBytes(h, p, (DWORD)strlen(p)) && WriteBytes(h, "\n", 1); }
        else ok = FALSE;
        free(v); free(p);
    }
    return CommitFile(h, tmp, f, ok);
}
BOOL OrdCommit(void) {
    if (OrdSave()) return TRUE;
    // Başarısız yazım sonrası bir sonraki okumada diskteki son geçerli sıraya dön.
    for (int i = 0; i < nO; i++) free(O[i].key);
    free(O_idx); O_idx = NULL; O_cap = nO = 0;
    O_loaded = O_failed = FALSE;
    Msg(NULL, TR(L"Dosya yazılamadı."), MB_ICONWARNING);
    return FALSE;
}
int OrdGet(const wchar_t *view, const wchar_t *path) {
    OrdLoad();
    wchar_t key[MAX_PATH + 16]; OrdKey(view, path, key);
    int i = OrdFind(key); return i >= 0 ? O[i].order : 0;
}
void OrdSet(const wchar_t *view, const wchar_t *path, int order) { OrdLoad(); wchar_t key[MAX_PATH + 16]; OrdKey(view, path, key); OrdPut(key, order); }
// yeniden adlandırma/taşıma: bu yol (ve klasörse içindekiler) bütün görünümlerde yeni yola geçer
void OrdRename(const wchar_t *from, const wchar_t *to) {
    OrdLoad();
    wchar_t lf[MAX_PATH], lt[MAX_PATH]; lstrcpynW(lf, from, MAX_PATH); lstrcpynW(lt, to, MAX_PATH);
    CharLowerBuffW(lf, (DWORD)wcslen(lf)); CharLowerBuffW(lt, (DWORD)wcslen(lt));
    size_t L = wcslen(lf); BOOL changed = FALSE;
    for (int i = 0; i < nO; i++) {
        wchar_t *p = wcschr(O[i].key, L'\t'); if (!p) continue; p++;
        if (wcsncmp(p, lf, L) || (p[L] && p[L] != L'\\')) continue;
        wchar_t nk[MAX_PATH * 2 + 16];
        _snwprintf(nk, ARRAYSIZE(nk) - 1, L"%.*ls%ls%ls", (int)(p - O[i].key), O[i].key, lt, p + L); nk[ARRAYSIZE(nk) - 1] = 0;
        if (wcslen(nk) > MAX_PATH + 15) continue;
        wchar_t *d = _wcsdup(nk); if (!d) { O_failed = TRUE; break; }
        free(O[i].key); O[i].key = d; changed = TRUE;
    }
    if (changed || O_failed) { OrdReindex(); OrdCommit(); }
}
