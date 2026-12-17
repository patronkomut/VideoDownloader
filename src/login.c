// VideoDownloader - program içi giriş penceresi (Microsoft Edge WebView2)
// Kullanıcı siteye bu pencerede kendi hesabıyla giriş yapar; "Girişi tamamladım"a basınca bu pencerenin
// çerezleri DPAPI ile korunur ve
// indirici (yt-dlp) giriş isteyen videolarda bu dosyayı kullanır. Oturum bilgileri yalnızca bu bilgisayarda kalır.
#define COBJMACROS
#include "common.h"
#include "ui.h"
#include "images.h"
#include "wv/WebView2.h"

typedef HRESULT (STDAPICALLTYPE *CreateEnvFn)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions *, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *);
enum { ID_LG_URL = 900, ID_LG_GO, ID_LG_DONE, ID_LG_CANCEL };
static HWND L_wnd, L_url, L_go, L_done, L_cancel, L_info;
static ICoreWebView2Controller *L_ctl;
static ICoreWebView2 *L_wv;
static volatile int L_result;     // 0 sürüyor, 1 tamam, 2 iptal
static wchar_t L_dataDir[MAX_PATH];
// video yakalama kipi: sayfanın yüklediği video akışları
static int L_catch = 0, L_nCand = 0, L_picked = -1;
typedef struct { wchar_t url[2048]; int kind; ULONGLONG size; } Cand;   // kind: 3 m3u8/mpd ana liste, 2 m3u8/mpd, 1 dosya
static Cand *L_cand = NULL;
static wchar_t L_pickTitle[MAX_PATH], L_pickUa[300], L_pickPage[2048];
static const wchar_t *L_page;
static UINT_PTR L_snapshot;
static BOOL L_loaded;

void LoginPaths(wchar_t *dataDir, wchar_t *cookieFile) {
    wchar_t base[MAX_PATH] = L"";
    wchar_t *la = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) {
        if (wcslen(la) + 48 < MAX_PATH) PathJoin(base, la, L"VideoDownloader\\oturum");
        CoTaskMemFree(la);
    }
    if (dataDir) lstrcpynW(dataDir, base, MAX_PATH);
    if (cookieFile) {
        cookieFile[0] = 0;
        if (base[0]) PathJoin(cookieFile, base, L"cookies.dat");
    }
}

// Kalıcı kopyayı yalnızca geçerli Windows kullanıcısı açabilir.
// yt-dlp için her iş ayrı bir geçici Netscape dosyası kullanır.
#include <wincrypt.h>
static BOOL SessionWrite(const wchar_t *file, const DATA_BLOB *data) {
    HANDLE h = CreateFileW(file, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD n;
    BOOL ok = WriteFile(h, data->pbData, data->cbData, &n, NULL) && n == data->cbData && FlushFileBuffers(h);
    return CloseHandle(h) && ok;
}

static BOOL SessionConvert(const wchar_t *source, BOOL protect, wchar_t *result) {
    wchar_t dir[MAX_PATH], saved[MAX_PATH], temp[MAX_PATH];
    LoginPaths(dir, saved);
    if (!dir[0]) return FALSE;
    SHCreateDirectoryExW(NULL, dir, NULL);
    HANDLE h = CreateFileW(source, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER size;
    DATA_BLOB in = {0}, out = {0};
    if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && size.QuadPart <= (protect ? 16 : 17) * 1024 * 1024) {
        in.cbData = size.LowPart;
        in.pbData = malloc(in.cbData);
    }
    DWORD n;
    BOOL ok = in.pbData && ReadFile(h, in.pbData, in.cbData, &n, NULL) && n == in.cbData;
    CloseHandle(h);
    if (ok) ok = protect
        ? CryptProtectData(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out)
        : CryptUnprotectData(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out);
    if (in.pbData) { SecureZeroMemory(in.pbData, in.cbData); free(in.pbData); }
    if (!ok) return FALSE;
    ok = GetTempFileNameW(dir, L"vds", 0, temp) != 0;
    if (ok) {
        ok = SessionWrite(temp, &out);
        if (ok && protect) ok = MoveFileExW(temp, saved, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (ok && !protect) lstrcpynW(result, temp, MAX_PATH);
        if (!ok) DeleteFileW(temp);
    }
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return ok;
}
BOOL SessionImport(const wchar_t *source) { return SessionConvert(source, TRUE, NULL); }
BOOL SessionTemp(wchar_t *result) {
    wchar_t saved[MAX_PATH]; LoginPaths(NULL, saved);
    return SessionConvert(saved, FALSE, result);
}
void SessionInit(void) {
#ifndef VD_TEST
    wchar_t dir[MAX_PATH], saved[MAX_PATH], path[MAX_PATH];
    LoginPaths(dir, saved);
    if (!dir[0] || !DirExists(dir)) return;
    PathJoin(path, dir, L"vds*.tmp");
    WIN32_FIND_DATAW fd;
    HANDLE find = FindFirstFileW(path, &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            size_t len = wcslen(fd.cFileName);
            if (len < 8 || len > 11 || wcsspn(fd.cFileName + 3, L"0123456789abcdefABCDEF") != len - 7) continue;
            PathJoin(path, dir, fd.cFileName);
            DeleteFileW(path);
        } while (FindNextFileW(find, &fd));
        FindClose(find);
    }
    PathJoin(path, dir, L"cookies.txt");
    if (FileExists(path) && !FileExists(saved) && SessionImport(path)) DeleteFileW(path);
#endif
}
BOOL SessionForget(void) {
    wchar_t dir[MAX_PATH], saved[MAX_PATH], old[MAX_PATH];
    LoginPaths(dir, saved);
    if (!dir[0]) return FALSE;
    PathJoin(old, dir, L"cookies.txt");
    BOOL ok = DeleteFileW(old) || GetLastError() == ERROR_FILE_NOT_FOUND;
    return (DeleteFileW(saved) || GetLastError() == ERROR_FILE_NOT_FOUND) && ok;
}

// ---------- WebView2 yükleyici: programın içinden çıkarılır ----------
static CreateEnvFn LoadWv(void) {
    static CreateEnvFn fn = NULL;
    if (fn) return fn;
    wchar_t dll[MAX_PATH]; PathJoin(dll, g_tools, L"WebView2Loader.dll");
    if (!FileExists(dll)) {
        HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(200), (LPCWSTR)RT_RCDATA);
        if (!r) return NULL;
        HGLOBAL g = LoadResource(NULL, r); DWORD n = SizeofResource(NULL, r); void *p = LockResource(g);
        wchar_t tmp[MAX_PATH];
        if (!p || !n || !GetTempFileNameW(g_tools, L"wvl", 0, tmp)) return NULL;
        HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) { DeleteFileW(tmp); return NULL; }
        if (!CommitFile(f, tmp, dll, WriteBytes(f, p, n))) return NULL;
    }
    HMODULE m = LoadLibraryExW(dll, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (m) fn = (CreateEnvFn)(void *)GetProcAddress(m, "CreateCoreWebView2EnvironmentWithOptions");
    if (m && !fn) FreeLibrary(m);
    return fn;
}

// ---------- COM geri çağırma nesneleri (sabit ömürlü) ----------
static HRESULT STDMETHODCALLTYPE H_QI(void *This, REFIID riid, void **ppv) { (void)riid; *ppv = This; return S_OK; }
static ULONG STDMETHODCALLTYPE H_Add(void *This) { (void)This; return 1; }
static ULONG STDMETHODCALLTYPE H_Rel(void *This) { (void)This; return 1; }

static void Layout(void) {
    if (!L_wnd) return;
    RECT r; GetClientRect(L_wnd, &r);
    int top = S(100), x = S(16), y = S(52), h = S(34);
    MoveWindow(L_info, x, S(12), r.right - 2 * x, S(32), TRUE);
    int bw = S(230), cw = S(90), gw = S(60);
    MoveWindow(L_cancel, r.right - x - cw, y, cw, h, TRUE);
    MoveWindow(L_done, r.right - x - cw - S(8) - bw, y, bw, h, TRUE);
    MoveWindow(L_go, r.right - x - cw - S(8) - bw - S(8) - gw, y, gw, h, TRUE);
    MoveWindow(L_url, x, y + S(4), r.right - x - cw - S(8) - bw - S(8) - gw - S(8) - x, h - S(8), TRUE);
    if (L_ctl) { RECT b = { 0, top, r.right, r.bottom }; ICoreWebView2Controller_put_Bounds(L_ctl, b); }
}

static HRESULT STDMETHODCALLTYPE Loaded(ICoreWebView2NavigationCompletedEventHandler *self, ICoreWebView2 *s,
                                         ICoreWebView2NavigationCompletedEventArgs *args) {
    (void)self;
    if (s != L_wv || !L_page) return S_OK;
    BOOL success = FALSE;
    ICoreWebView2NavigationCompletedEventArgs_get_IsSuccess(args,&success);
    LPWSTR url = NULL;
    L_loaded = success && SUCCEEDED(ICoreWebView2_get_Source(s,&url)) && UrlOk(url);
    CoTaskMemFree(url);
    EnableWindow(L_done, L_loaded && !L_snapshot);
    return S_OK;
}
static ICoreWebView2NavigationCompletedEventHandlerVtbl LoadedVt = { (void *)H_QI, (void *)H_Add, (void *)H_Rel, Loaded };
static ICoreWebView2NavigationCompletedEventHandler LoadedH = { &LoadedVt };

// adres değişince kutuyu güncelle
static void UpdateCatchUi(void);
static HRESULT STDMETHODCALLTYPE Src_Invoke(ICoreWebView2SourceChangedEventHandler *This, ICoreWebView2 *s, ICoreWebView2SourceChangedEventArgs *a) {
    (void)This;
    if (s != L_wv) return S_OK;
    BOOL newDoc = FALSE;
    if (L_page && SUCCEEDED(ICoreWebView2SourceChangedEventArgs_get_IsNewDocument(a,&newDoc)) && newDoc) {
        L_loaded = FALSE;
        EnableWindow(L_done,FALSE);
        if (L_snapshot) {
            PageCancel();
            PostMessageW(L_wnd,WM_PAGE_READY,L_snapshot,0);
        }
    }
    if (L_catch && L_picked < 0 && SUCCEEDED(ICoreWebView2SourceChangedEventArgs_get_IsNewDocument(a, &newDoc)) && newDoc) {
        L_nCand = 0;
        UpdateCatchUi();
    }
    LPWSTR u = NULL;
    if (SUCCEEDED(ICoreWebView2_get_Source(s, &u)) && u) { SetWindowTextW(L_url, u); CoTaskMemFree(u); }
    return S_OK;
}
static ICoreWebView2SourceChangedEventHandlerVtbl SrcVt = { (void *)H_QI, (void *)H_Add, (void *)H_Rel, Src_Invoke };
static ICoreWebView2SourceChangedEventHandler SrcH = { &SrcVt };

// ---------- video yakalama: yanıt başlıklarından video akışlarını tanı ----------
static BOOL HasI(const wchar_t *s, const wchar_t *sub) {
    size_t n = wcslen(sub);
    for (; *s; s++) if (!_wcsnicmp(s, sub, n)) return TRUE;
    return FALSE;
}
static void UpdateCatchUi(void) {
    if (!L_catch || !L_done) return;
    wchar_t t[160];
    if (L_nCand) { _snwprintf(t, 159, TR(L"  Bulunan videoyu indir (%d)"), L_nCand); t[159] = 0; }
    else lstrcpynW(t, TR(L"  Video aranıyor..."), 160);
    SetWindowTextW(L_done, t); EnableWindow(L_done, L_nCand > 0); InvalidateRect(L_done, NULL, FALSE);
}
static void AddCand(const wchar_t *uri, const wchar_t *ctype, ULONGLONG size) {
    if (!L_cand || L_picked >= 0 || !UrlOk(uri) || HasI(ctype, L"text/html") || HasI(ctype, L"image/")) return;
    wchar_t path[2048]; lstrcpynW(path, uri, 2048);
    path[wcscspn(path, L"?#")] = 0;
    const wchar_t *ext = wcsrchr(path, L'.');
    if (!ext) ext = L"";
    BOOL list = HasI(ctype, L"mpegurl") || HasI(ctype, L"dash+xml") || !_wcsicmp(ext, L".m3u8") || !_wcsicmp(ext, L".mpd");
    BOOL file = !list && (HasI(ctype, L"video/") || !_wcsicmp(ext, L".mp4") || !_wcsicmp(ext, L".webm") || !_wcsicmp(ext, L".flv") || !_wcsicmp(ext, L".mov"));
    if (!list && !file) return;
    // parça dosyaları (HLS .ts, DASH .m4s) ve küçük önizlemeler tek başına video değildir
    if (file && (HasI(ctype, L"mp2t") || HasI(ctype, L"iso.segment") || !_wcsicmp(ext, L".ts") || !_wcsicmp(ext, L".m4s") || HasI(path, L"/seg-") || HasI(path, L"/segment"))) return;
    if (file && size && size < 300 * 1024) return;
    for (int i = 0; i < L_nCand; i++) {
        if (!wcscmp(L_cand[i].url, uri)) { if (size > L_cand[i].size) L_cand[i].size = size; return; }
    }
    if (L_nCand >= 64) return;
    Cand *c = &L_cand[L_nCand++];
    lstrcpynW(c->url, uri, 2048); c->size = size;
    // ilk görülen liste genelde ana listedir (bütün kaliteleri içerir)
    c->kind = list ? 2 : 1;
    if (list) { BOOL anyList = FALSE; for (int i = 0; i < L_nCand - 1; i++) if (L_cand[i].kind >= 2) anyList = TRUE; if (!anyList || HasI(path, L"master") || HasI(path, L"playlist.m3u8") || HasI(path, L".mpd")) c->kind = 3; }
    UpdateCatchUi();
}
static int BestCand(void) {
    int b = -1;
    for (int i = 0; i < L_nCand; i++) {
        if (b < 0 || L_cand[i].kind > L_cand[b].kind || (L_cand[i].kind == L_cand[b].kind && L_cand[i].kind == 1 && L_cand[i].size > L_cand[b].size)) b = i;
    }
    return b;
}
static HRESULT STDMETHODCALLTYPE Resp_Invoke(ICoreWebView2WebResourceResponseReceivedEventHandler *This, ICoreWebView2 *s, ICoreWebView2WebResourceResponseReceivedEventArgs *a) {
    (void)This;
    if (s != L_wv || L_picked >= 0) return S_OK;
    ICoreWebView2WebResourceRequest *rq = NULL; ICoreWebView2WebResourceResponseView *rs = NULL;
    LPWSTR uri = NULL;
    if (SUCCEEDED(ICoreWebView2WebResourceResponseReceivedEventArgs_get_Request(a, &rq)) && rq && SUCCEEDED(ICoreWebView2WebResourceRequest_get_Uri(rq, &uri)) && uri
        && SUCCEEDED(ICoreWebView2WebResourceResponseReceivedEventArgs_get_Response(a, &rs)) && rs) {
        int status = 0; ICoreWebView2WebResourceResponseView_get_StatusCode(rs, &status);
        if (status == 200 || status == 206) {
            ICoreWebView2HttpResponseHeaders *hd = NULL; LPWSTR ct = NULL, cl = NULL, cr = NULL;
            ULONGLONG size = 0;
            if (SUCCEEDED(ICoreWebView2WebResourceResponseView_get_Headers(rs, &hd)) && hd) {
                ICoreWebView2HttpResponseHeaders_GetHeader(hd, L"Content-Type", &ct);
                if (SUCCEEDED(ICoreWebView2HttpResponseHeaders_GetHeader(hd, L"Content-Range", &cr)) && cr) { wchar_t *sl = wcschr(cr, L'/'); if (sl) size = _wcstoui64(sl + 1, NULL, 10); }
                if (!size && SUCCEEDED(ICoreWebView2HttpResponseHeaders_GetHeader(hd, L"Content-Length", &cl)) && cl) size = _wcstoui64(cl, NULL, 10);
                ICoreWebView2HttpResponseHeaders_Release(hd);
            }
            AddCand(uri, ct ? ct : L"", size);
            if (ct) CoTaskMemFree(ct); if (cl) CoTaskMemFree(cl); if (cr) CoTaskMemFree(cr);
        }
    }
    if (uri) CoTaskMemFree(uri);
    if (rq) ICoreWebView2WebResourceRequest_Release(rq);
    if (rs) ICoreWebView2WebResourceResponseView_Release(rs);
    return S_OK;
}
static ICoreWebView2WebResourceResponseReceivedEventHandlerVtbl RespVt = { (void *)H_QI, (void *)H_Add, (void *)H_Rel, Resp_Invoke };
static ICoreWebView2WebResourceResponseReceivedEventHandler RespH = { &RespVt };

static wchar_t L_start[2048];
static HRESULT STDMETHODCALLTYPE Ctl_Invoke(ICoreWebView2CreateCoreWebView2ControllerCompletedHandler *This, HRESULT hr, ICoreWebView2Controller *c) {
    (void)This;
    if (FAILED(hr) || !c || !L_wnd) { L_result = 3; return S_OK; }
    L_ctl = c; ICoreWebView2Controller_AddRef(c);
    if (FAILED(ICoreWebView2Controller_get_CoreWebView2(c, &L_wv)) || !L_wv) { L_result=3; return S_OK; }
    EventRegistrationToken t;
    ICoreWebView2_add_SourceChanged(L_wv, &SrcH, &t);
    if (L_page && FAILED(ICoreWebView2_add_NavigationCompleted(L_wv,&LoadedH,&t))) L_result = 3;
    if (L_catch) {
        ICoreWebView2_2 *w2 = NULL;
        if (SUCCEEDED(ICoreWebView2_QueryInterface(L_wv, &IID_ICoreWebView2_2, (void **)&w2)) && w2) {
            if (FAILED(ICoreWebView2_2_add_WebResourceResponseReceived(w2, &RespH, &t))) L_result = 4;
            ICoreWebView2_2_Release(w2);
        } else L_result = 4;   // WebView2 çok eski
    }
    Layout();
    if (L_start[0]) ICoreWebView2_Navigate(L_wv, L_start);
    else if (L_page) { EnableWindow(L_go, TRUE); SetFocus(L_url); TestLog("PAGE ready"); }
    return S_OK;
}
static ICoreWebView2CreateCoreWebView2ControllerCompletedHandlerVtbl CtlVt = { (void *)H_QI, (void *)H_Add, (void *)H_Rel, Ctl_Invoke };
static ICoreWebView2CreateCoreWebView2ControllerCompletedHandler CtlH = { &CtlVt };

static HRESULT STDMETHODCALLTYPE Env_Invoke(ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler *This, HRESULT hr, ICoreWebView2Environment *e) {
    (void)This;
    if (FAILED(hr) || !e || !L_wnd) { L_result = 3; return S_OK; }
    if (FAILED(ICoreWebView2Environment_CreateCoreWebView2Controller(e, L_wnd, &CtlH))) L_result=3;
    return S_OK;
}
static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandlerVtbl EnvVt = { (void *)H_QI, (void *)H_Add, (void *)H_Rel, Env_Invoke };
static ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler EnvH = { &EnvVt };

// çerezleri Netscape (cookies.txt) biçiminde yaz
static int L_ncookies = -1;
static HRESULT STDMETHODCALLTYPE Ck_Invoke(ICoreWebView2GetCookiesCompletedHandler *This, HRESULT hr, ICoreWebView2CookieList *list) {
    (void)This;
    L_ncookies = 0;
    if (SUCCEEDED(hr) && list) {
        wchar_t tmp[MAX_PATH];
        if (L_dataDir[0] && GetTempFileNameW(L_dataDir, L"vds", 0, tmp)) {
            const char *hd = "# Netscape HTTP Cookie File\n# VideoDownloader giris penceresi\n\n";
            HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, 0, NULL);
            DWORD wr;
            BOOL ok = f != INVALID_HANDLE_VALUE && WriteFile(f, hd, (DWORD)strlen(hd), &wr, NULL) && wr == strlen(hd);
            UINT n = 0; ICoreWebView2CookieList_get_Count(list, &n);
            for (UINT i = 0; ok && i < n; i++) {
                ICoreWebView2Cookie *c = NULL;
                if (FAILED(ICoreWebView2CookieList_GetValueAtIndex(list, i, &c)) || !c) continue;
                LPWSTR name = NULL, val = NULL, dom = NULL, path = NULL; double exp = 0; BOOL sec = FALSE, ho = FALSE, sess = FALSE;
                ICoreWebView2Cookie_get_Name(c, &name); ICoreWebView2Cookie_get_Value(c, &val);
                ICoreWebView2Cookie_get_Domain(c, &dom); ICoreWebView2Cookie_get_Path(c, &path);
                ICoreWebView2Cookie_get_Expires(c, &exp); ICoreWebView2Cookie_get_IsSecure(c, &sec);
                ICoreWebView2Cookie_get_IsHttpOnly(c, &ho); ICoreWebView2Cookie_get_IsSession(c, &sess);
                if (name && dom) {
                    char *u8n = ToUtf8(name), *u8v = ToUtf8(val ? val : L""), *u8d = ToUtf8(dom), *u8p = ToUtf8(path && path[0] ? path : L"/");
                    char line[8192];
                    int k = snprintf(line, sizeof(line), "%s%s\t%s\t%s\t%s\t%lld\t%s\t%s\n", ho ? "#HttpOnly_" : "", u8d, u8d[0] == '.' ? "TRUE" : "FALSE",
                                     u8p, sec ? "TRUE" : "FALSE", (sess || exp <= 0) ? 0LL : (long long)exp, u8n, u8v);
                    ok = k > 0 && k < (int)sizeof(line) && WriteFile(f, line, k, &wr, NULL) && wr == (DWORD)k;
                    if (ok) L_ncookies++;
                    free(u8n); free(u8v); free(u8d); free(u8p);
                }
                if (name) CoTaskMemFree(name); if (val) CoTaskMemFree(val); if (dom) CoTaskMemFree(dom); if (path) CoTaskMemFree(path);
                ICoreWebView2Cookie_Release(c);
            }
            if (f != INVALID_HANDLE_VALUE && !CloseHandle(f)) ok = FALSE;
            if (!ok || !L_ncookies || !SessionImport(tmp)) L_ncookies = 0;
            DeleteFileW(tmp);
        }
    }
    L_result = 1;
    return S_OK;
}
static ICoreWebView2GetCookiesCompletedHandlerVtbl CkVt = { (void *)H_QI, (void *)H_Add, (void *)H_Rel, Ck_Invoke };
static ICoreWebView2GetCookiesCompletedHandler CkH = { &CkVt };

static void Go(void) {
    if (!L_wv || L_snapshot) return;
    wchar_t u[2048]; GetWindowTextW(L_url, u, 2048);
    wchar_t full[2100];
    if (_wcsnicmp(u, L"http://", 7) && _wcsnicmp(u, L"https://", 8)) swprintf(full, ARRAYSIZE(full), L"https://%ls", u); else lstrcpyW(full, u);
    if (!UrlOk(full)) { MessageBeep(MB_ICONWARNING); return; }
    if (L_page) { L_loaded = FALSE; EnableWindow(L_done,FALSE); }
    ICoreWebView2_Navigate(L_wv, full);
}
static WNDPROC L_editOld;
static LRESULT CALLBACK EditProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && w == VK_RETURN) { Go(); return 0; }
    if (m == WM_CHAR && w == VK_RETURN) return 0;
    return CallWindowProcW(L_editOld, h, m, w, l);
}
static LRESULT CALLBACK LoginProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_TIMER:
        if (w == 91 && L_snapshot) SendMessageW(h, WM_PAGE_READY, L_snapshot, 0);
        return 0;
    case WM_PAGE_READY:
        if (!L_page || !L_snapshot || w != L_snapshot) return 0;
        KillTimer(h,91);
        PageCancel(); L_snapshot = 0;
        if (l) L_result = 1;
        else {
            EnableWindow(L_done,L_loaded); EnableWindow(L_go,TRUE);
            SetWindowTextW(L_done,TR(L"Tüm sayfayı kaydet"));
            Msg(h,TR(L"Sayfa kaydedilemedi. Sayfa yüklendikten sonra tekrar dene."),MB_ICONWARNING);
        }
        return 0;
    case WM_SIZE: Layout(); return 0;
    case WM_COMMAND:
        if (LOWORD(w) == ID_LG_GO) Go();
        else if (LOWORD(w) == ID_LG_CANCEL) L_result = 2;
        else if (LOWORD(w) == ID_LG_DONE) {
            if (L_page) {
                if (!L_wv || !L_loaded || L_snapshot) return 0;
                L_snapshot = PageStart(L_wv,h,L_page);
                if (!L_snapshot) { Msg(h,TR(L"Sayfa kaydedilemedi. Sayfa yüklendikten sonra tekrar dene."),MB_ICONWARNING); return 0; }
                EnableWindow(L_done,FALSE); EnableWindow(L_go,FALSE);
                SetWindowTextW(L_done,TR(L"Hazırlanıyor, lütfen bekleyin..."));
                SetTimer(h,91,45000,NULL);
                return 0;
            }
            if (!L_wv) { L_result = 2; return 0; }
            if (L_catch) {
                if (!L_nCand || L_picked >= 0) return 0;
                L_picked = BestCand();
                LPWSTR t = NULL;
                if (SUCCEEDED(ICoreWebView2_get_DocumentTitle(L_wv, &t)) && t) { lstrcpynW(L_pickTitle, t, MAX_PATH); CoTaskMemFree(t); }
                if (SUCCEEDED(ICoreWebView2_get_Source(L_wv, &t)) && t) { lstrcpynW(L_pickPage, t, 2048); CoTaskMemFree(t); }
                ICoreWebView2Settings *st = NULL; ICoreWebView2Settings2 *st2 = NULL;
                if (SUCCEEDED(ICoreWebView2_get_Settings(L_wv, &st)) && st) {
                    if (SUCCEEDED(ICoreWebView2Settings_QueryInterface(st, &IID_ICoreWebView2Settings2, (void **)&st2)) && st2) {
                        if (SUCCEEDED(ICoreWebView2Settings2_get_UserAgent(st2, &t)) && t) { lstrcpynW(L_pickUa, t, 300); CoTaskMemFree(t); }
                        ICoreWebView2Settings2_Release(st2);
                    }
                    ICoreWebView2Settings_Release(st);
                }
            }
            ICoreWebView2_2 *w2 = NULL; ICoreWebView2CookieManager *cm = NULL;
            if (SUCCEEDED(ICoreWebView2_QueryInterface(L_wv, &IID_ICoreWebView2_2, (void **)&w2)) && w2
                && SUCCEEDED(ICoreWebView2_2_get_CookieManager(w2, &cm)) && cm) {
                EnableWindow(L_done, FALSE);
                if (FAILED(ICoreWebView2CookieManager_GetCookies(cm, L"", &CkH))) L_result = 3;
                ICoreWebView2CookieManager_Release(cm);
            } else L_result = 3;
            if (w2) ICoreWebView2_2_Release(w2);
        }
        return 0;
    case WM_DRAWITEM: DrawButton((DRAWITEMSTRUCT *)l); return TRUE;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_EDIT); return (LRESULT)g_brEdit;
    case WM_CTLCOLORSTATIC: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_BG); return (LRESULT)g_brBg;
    case WM_ERASEBKGND: { RECT r; GetClientRect(h, &r); FillRect((HDC)w, &r, g_brBg); return 1; }
    case WM_CLOSE: L_result = 2; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// Pencereyi açar, kullanıcı bitirene kadar bekler. Dönüş: kaydedilen çerez sayısı (>0 başarı), 0 iptal, -1 WebView2 yok.
static int BrowserWindow(const wchar_t *startUrl);
BOOL PicturePage(const wchar_t *path) {
    if (L_wnd) return FALSE;
    L_page = path; L_loaded = FALSE; L_catch = 0; L_result = 0;
    BrowserWindow(NULL);
    PageCancel(); L_snapshot = 0; L_page = NULL;
    return L_result == 1;
}
int LoginWindow(const wchar_t *startUrl) { if (L_wnd) return 0; L_catch = 0; return BrowserWindow(startUrl); }
// Video yakalama: 2 yeni oturumla, 1 oturumsuz, 0 vazgeçildi, -1 WebView2 yok
int CatchWindow(const wchar_t *startUrl, wchar_t *media, int mediaCap, wchar_t *title, wchar_t *ua, wchar_t *page) {
    media[0] = title[0] = ua[0] = page[0] = 0;
    if (L_wnd) return 0;
    L_picked = -1;
    L_cand = (Cand *)calloc(64, sizeof(Cand)); L_nCand = 0;
    if (!L_cand) return 0;
    L_catch = 1; L_pickTitle[0] = L_pickUa[0] = L_pickPage[0] = 0;
    int r = BrowserWindow(startUrl);
    int b = L_picked;
    if (L_result == 1 && b >= 0) {
        lstrcpynW(media, L_cand[b].url, mediaCap);
        lstrcpynW(title, L_pickTitle, MAX_PATH); lstrcpynW(ua, L_pickUa, 300); lstrcpynW(page, L_pickPage, 2048);
        r = r > 0 ? 2 : 1;
    } else if (r > 0) r = 0;
    free(L_cand); L_cand = NULL; L_nCand = 0; L_catch = 0;
    return r;
}
static int BrowserWindow(const wchar_t *startUrl) {
    CreateEnvFn create = LoadWv();
    if (!create) {
        Msg(NULL, TR(L"Program içi giriş penceresi için Microsoft Edge WebView2 bileşeni bulunamadı.\n\nWindows 10 ve 11'de normalde yüklüdür. "
                  L"Yüklemek için: https://go.microsoft.com/fwlink/p/?LinkId=2124703"), MB_ICONWARNING);
        return -1;
    }
    static BOOL reg = FALSE;
    if (!reg) {
        WNDCLASSW wc = { 0 }; wc.lpfnWndProc = LoginProc; wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"VDGiris"; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
        RegisterClassW(&wc); reg = TRUE;
    }
    lstrcpynW(L_start, L_page ? L"" : startUrl && startUrl[0] ? startUrl : L"https://www.google.com", 2048);
    L_result = 0; L_ncookies = -1; L_ctl = NULL; L_wv = NULL;
    RECT mr; GetWindowRect(g_hwnd, &mr);
    int W = S(1100), H = S(780);
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA,0,&wa,0);
    W = min(W, wa.right-wa.left); H = min(H, wa.bottom-wa.top);
    mr.left = min(max(mr.left,wa.left),wa.right-W);
    mr.top = min(max(mr.top,wa.top),wa.bottom-H-S(30));
    mr.right = min(mr.right,wa.right);
    mr.right = max(mr.right,mr.left+W);
    L_wnd = CreateWindowExW(0, L"VDGiris", L_page ? TR(L"Tam sayfa görüntüsü") : L_catch ? TR(L"Videoyu sayfadan yakala – VideoDownloader") : TR(L"Siteye giriş yap – VideoDownloader"), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            mr.left + (mr.right - mr.left - W) / 2, mr.top + S(30), W, H, g_hwnd, NULL, GetModuleHandleW(NULL), NULL);
    L_info = CreateWindowW(L"STATIC", L_catch ? TR(L"Videoyu aşağıdaki sayfada oynat (gerekirse yaş doğrulamasını onayla ya da giriş yap). Video bulununca yeşil düğme açılır; ona basınca indirme başlar.")
                                            : TR(L"Aşağıda siteye kendi hesabınla giriş yap (gerekirse videonun sayfasını aç). Bitince yeşil düğmeye bas. Giriş bilgilerin yalnızca bu bilgisayarda kalır."),
                           WS_CHILD | WS_VISIBLE | SS_LEFT, 0, 0, 10, 10, L_wnd, NULL, NULL, NULL);
    L_url = CreateWindowExW(0, L"EDIT", L_start, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 10, 10, L_wnd, (HMENU)ID_LG_URL, NULL, NULL);
    L_editOld = (WNDPROC)SetWindowLongPtrW(L_url, GWLP_WNDPROC, (LONG_PTR)EditProc);
    L_go = Btn(L_wnd, TR(L"Git"), ID_LG_GO, 0, 0, 10, 10); BtnStyle(L_go, BST_GRAY, FALSE);
    L_done = Btn(L_wnd, TR(L"  Girişi tamamladım"), ID_LG_DONE, 0, 0, 10, 10); BtnStyle(L_done, BST_GREEN, FALSE);
    L_cancel = Btn(L_wnd, TR(L"Vazgeç"), ID_LG_CANCEL, 0, 0, 10, 10); BtnStyle(L_cancel, BST_GRAY, FALSE);
    UpdateCatchUi();
    SendMessageW(L_info, WM_SETFONT, (WPARAM)g_fNorm, TRUE); SendMessageW(L_url, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
    if (L_page) {
        SetWindowTextW(L_info,TR(L"Adresi gir ve Git'e bas. Sayfa yüklenince tüm sayfayı tek PNG olarak kaydet."));
        SetWindowTextW(L_done,TR(L"Tüm sayfayı kaydet"));
        SendMessageW(L_url,0x1501,TRUE,(LPARAM)L"https://");
        EnableWindow(L_done,FALSE); EnableWindow(L_go,FALSE);
    }
    Layout();
    ShowWindow(L_wnd, SW_SHOW);
    EnableWindow(g_hwnd, FALSE);
    LoginPaths(L_dataDir, NULL); SHCreateDirectoryExW(NULL, L_dataDir, NULL);
    wchar_t ud[MAX_PATH]; PathJoin(ud, L_dataDir, L"tarayici");
    if (FAILED(create(NULL, ud, NULL, &EnvH))) L_result = 3;
    MSG msg;
    while (!L_result && GetMessageW(&msg, NULL, 0, 0)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (L_result == 3) Msg(L_wnd, TR(L"Giriş penceresi açılamadı (WebView2 başlatılamadı)."), MB_ICONWARNING);
    if (L_result == 4) { Msg(L_wnd, TR(L"Video yakalama için Microsoft Edge WebView2 bileşeninin güncellenmesi gerekiyor. Windows Update'i çalıştırıp tekrar dene."), MB_ICONWARNING); L_result = 3; }
    EnableWindow(g_hwnd, TRUE);
    if (L_page) { PageCancel(); L_snapshot = 0; }
    if (L_ctl) { ICoreWebView2Controller_Close(L_ctl); ICoreWebView2Controller_Release(L_ctl); L_ctl = NULL; }
    if (L_wv) { ICoreWebView2_Release(L_wv); L_wv = NULL; }
    DestroyWindow(L_wnd); L_wnd = NULL;
    SetForegroundWindow(g_hwnd);
    return L_result == 1 ? (L_ncookies > 0 ? L_ncookies : 0) : (L_result == 3 ? -1 : 0);
}
