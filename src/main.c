// VideoDownloader - ana pencere, ayarlar, ilk açılış
#include "images.h"
#include "ui.h"

static const char MAGIC[8] = {'Y','T','H','Z','P','A','Y','L'};
enum { ID_SEC0 = 200, ID_SEC1, ID_SEC2, ID_SEC3, ID_LANG, ID_IMAGES };

HWND g_hwnd;
HFONT g_fTitle, g_fBig, g_fNorm, g_fSmall, g_fTiny, g_fIcon, g_fIconBig, g_fSemi;
HBRUSH g_brBg, g_brPanel, g_brWhite, g_brRow, g_brEdit;
double g_scale = 1.0;
wchar_t g_tools[MAX_PATH], g_root[MAX_PATH], g_dirV[MAX_PATH], g_dirA[MAX_PATH], g_dirP[MAX_PATH],
        g_dirE[MAX_PATH], g_dirR[MAX_PATH], g_meta[MAX_PATH], g_ini[MAX_PATH];
volatile BOOL g_ready = FALSE, g_updating = FALSE;

static HWND g_sec[5], g_langBtn;
static int g_secSel = 0;
static wchar_t g_status[512] = L"";
const wchar_t *StatusTextNow(void) { return g_status; }

// ---------- ayarlar ----------
static wchar_t g_updOld[MAX_PATH];   // "--guncellendi <eski exe>" ile açıldıysak eski sürümün yolu
int GetSettingInt(const wchar_t *key, int def) { return (int)GetPrivateProfileIntW(L"Ayarlar", key, def, g_ini); }
void SaveSetting(const wchar_t *key, const wchar_t *v) { WritePrivateProfileStringW(L"Ayarlar", key, v, g_ini); }
void SaveSettingInt(const wchar_t *key, int v) { wchar_t t[16]; wsprintfW(t, L"%d", v); SaveSetting(key, t); }
// Eski ayar dosyası Windows'un yerel kod sayfasındaydı: o sayfada olmayan harfler (ör. Türkçe Windows'ta Rusça klasör adı) "?" oluyor,
// kaydedilen klasör ya da güncelleme yolu bulunamıyordu. Dosya bir kez UTF-16'ya çevrilir; Windows bundan sonra öyle yazar.
static void IniToUnicode(void) {
    HANDLE f = CreateFileW(g_ini, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD n = 0; char *old = NULL; wchar_t *wide = NULL; int len = 0;
    if (f == INVALID_HANDLE_VALUE) { if (GetLastError() != ERROR_FILE_NOT_FOUND) return; }
    else {
        DWORD size = GetFileSize(f, NULL);
        BOOL ok = size <= 1 << 20 && (old = malloc((size_t)size + 1)) && ReadFile(f, old, size, &n, NULL) && n == size;
        CloseHandle(f);
        if (!ok || (n >= 2 && (BYTE)old[0] == 0xFF && (BYTE)old[1] == 0xFE) || memchr(old, 0, n)) { free(old); return; }
        len = n ? MultiByteToWideChar(CP_ACP, 0, old, (int)n, NULL, 0) : 0;
        if (n && (!len || !(wide = malloc(len * sizeof(wchar_t))) || MultiByteToWideChar(CP_ACP, 0, old, (int)n, wide, len) != len)) { free(old); free(wide); return; }
    }
    wchar_t tmp[MAX_PATH + 8]; _snwprintf(tmp, MAX_PATH + 7, L"%ls.yeni", g_ini); tmp[MAX_PATH + 7] = 0;
    HANDLE o = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (o != INVALID_HANDLE_VALUE) {
        WORD bom = 0xFEFF;
        CommitFile(o, tmp, g_ini, WriteBytes(o, &bom, 2) && (!len || WriteBytes(o, wide, (DWORD)len * sizeof(wchar_t))));
    }
    free(old); free(wide);
}
// Kitaplık klasör adları: eski (Türkçe) kurulumlarda ve Türkçe arayüzde Türkçe, diğerlerinde İngilizce. İlk açılışta bir kez seçilir.
static BOOL g_trDirs = TRUE;
static void ChooseDirNames(void) {
    wchar_t v[8] = L""; GetPrivateProfileStringW(L"Ayarlar", L"KlasorAdlari", L"", v, 8, g_ini);
    if (v[0]) { g_trDirs = !lstrcmpiW(v, L"tr"); return; }
    wchar_t t[MAX_PATH]; PathJoin(t, g_root, L"Videolar");
    g_trDirs = DirExists(t) || LangIsTr();
    SaveSetting(L"KlasorAdlari", g_trDirs ? L"tr" : L"en");
}
static const wchar_t *DirName(int i) {   // 0 video, 1 ses, 2 kayıt, 3 oynatma listeleri, 4 düzenlenenler
    static const wchar_t *trn[5] = { L"Videolar", L"Ses", L"Kayıtlar", L"Oynatma Listeleri", L"Düzenlenenler" };
    static const wchar_t *enn[5] = { L"Videos", L"Audio", L"Recordings", L"Playlists", L"Edited" };
    return g_trDirs ? trn[i] : enn[i];
}
void ApplySettings(void) {
    wchar_t v[MAX_PATH] = L"";
    GetPrivateProfileStringW(L"Ayarlar", L"IndirmeKlasoru", L"", v, MAX_PATH, g_ini);
    if (v[0] && DirExists(v)) { lstrcpynW(g_dirV, v, MAX_PATH); lstrcpynW(g_dirA, v, MAX_PATH); }
    else { PathJoin(g_dirV, g_root, DirName(0)); PathJoin(g_dirA, g_root, DirName(1)); }
    v[0] = 0;
    GetPrivateProfileStringW(L"Ayarlar", L"KayitKlasoru", L"", v, MAX_PATH, g_ini);
    if (v[0] && DirExists(v)) lstrcpynW(g_dirR, v, MAX_PATH);
    else PathJoin(g_dirR, g_root, DirName(2));
    SHCreateDirectoryExW(NULL, g_dirV, NULL); SHCreateDirectoryExW(NULL, g_dirA, NULL);
    SHCreateDirectoryExW(NULL, g_dirR, NULL);
}
void SetStatusText(const wchar_t *t) {
    lstrcpynW(g_status, t, 512);
    RECT r; GetClientRect(g_hwnd, &r); r.top = r.bottom - S(32);
    InvalidateRect(g_hwnd, &r, FALSE);
}

// ---------- ilk açılış: araçları çıkar ----------
static wchar_t g_prepErr[300];   // araçlar internetten inemediyse kullanıcıya gösterilecek açıklama
static BOOL ToolsReady(void) {
    static const wchar_t *const files[] = {L"yt-dlp.exe", L"libmpv-2.dll", L"ffprobe.exe", L"ffmpeg.exe"};
    for (size_t i = 0; i < sizeof(files)/sizeof(*files); ++i) {
        wchar_t path[MAX_PATH];
        if (wcslen(g_tools) + wcslen(files[i]) + 2 > MAX_PATH) return FALSE;
        PathJoin(path, g_tools, files[i]);
        WIN32_FILE_ATTRIBUTE_DATA info;
        if (!GetFileAttributesExW(path, GetFileExInfoStandard, &info) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !(info.nFileSizeLow || info.nFileSizeHigh)) return FALSE;
    }
    return TRUE;
}
static BOOL ExtractPayload(void) {
    wchar_t self[MAX_PATH], tmpDir[MAX_PATH], zip[MAX_PATH], cmd[2048], sys[MAX_PATH];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    HANDLE f = CreateFileW(self, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER size, pos;
    if (!GetFileSizeEx(f, &size) || size.QuadPart <= 16) { CloseHandle(f); return FALSE; }
    pos.QuadPart = size.QuadPart - 16;
    if (!SetFilePointerEx(f, pos, NULL, FILE_BEGIN)) { CloseHandle(f); return FALSE; }
    unsigned char trailer[16]; DWORD rd = 0;
    if (!ReadFile(f, trailer, 16, &rd, NULL) || rd != 16) { CloseHandle(f); return FALSE; }
    if (memcmp(trailer + 8, MAGIC, 8) != 0) {
        // küçük program (GitHub'dan indirilen ~2 MB'lık exe): araç paketi içinde yok, bir kez internetten indirilir
        CloseHandle(f);
        GetTempPathW(MAX_PATH, tmpDir); PathJoin(zip, tmpDir, L"videodownloader_paket.zip");
        if (!UpdFetchPayload(zip, g_prepErr, 300)) return FALSE;
        goto unzip;
    }
    unsigned long long off = 0;
    memcpy(&off, trailer, 8);
    if (!off || off >= (unsigned long long)size.QuadPart - 16) { CloseHandle(f); return FALSE; }
    unsigned long long remain = (unsigned long long)size.QuadPart - 16 - off;
    GetTempPathW(MAX_PATH, tmpDir);
    PathJoin(zip, tmpDir, L"videodownloader_paket.zip");
    HANDLE o = CreateFileW(zip, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (o == INVALID_HANDLE_VALUE) { CloseHandle(f); return FALSE; }
    pos.QuadPart = (LONGLONG)off;
    BOOL seekOk = SetFilePointerEx(f, pos, NULL, FILE_BEGIN);
    const DWORD CH = 1 << 20;
    unsigned char *buf = (unsigned char *)malloc(CH);
    BOOL ok = seekOk && buf;
    while (ok && remain > 0) {
        DWORD want = remain > CH ? CH : (DWORD)remain, got = 0, wr = 0;
        if (!ReadFile(f, buf, want, &got, NULL) || got == 0) { ok = FALSE; break; }
        if (!WriteFile(o, buf, got, &wr, NULL) || wr != got) { ok = FALSE; break; }
        remain -= got;
    }
    free(buf); if (!CloseHandle(o)) ok = FALSE; CloseHandle(f);
    if (!ok) { DeleteFileW(zip); return FALSE; }
unzip:
    SHCreateDirectoryExW(NULL, g_tools, NULL);
    GetSystemDirectoryW(sys, MAX_PATH);
    wsprintfW(cmd, L"\"%s\\tar.exe\" -xf \"%s\" -C \"%s\"", sys, zip, g_tools);
    if (RunHidden(cmd, g_tools, 5 * 60 * 1000) != 0) {
        ShellUnzip(zip, g_tools);
    }
    DeleteFileW(zip);
    return ToolsReady();
}
static DWORD WINAPI CleanOldVersions(LPVOID p);
static int Today(void) {   // UTC gün numarası (günde bir kez yapılan işler için)
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    return (int)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 864000000000ULL);
}
static DWORD WINAPI PrepareThread(LPVOID p) {
    (void)p;
    wchar_t marker[MAX_PATH];
    PathJoin(marker, g_tools, L"hazir.txt");
    BOOL ok = TRUE;
    if (!FileExists(marker) || !ToolsReady()) {
        ok = ExtractPayload();
        if (ok) { HANDLE h = CreateFileW(marker, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    }
    PostMessageW(g_hwnd, WM_APP_READY, ok, 0);
    VdBackgroundThread(IDLE_PRIORITY_CLASS);
#ifndef VD_TEST
    if (ok) CleanOldVersions(NULL);   // test derlemesi kullanıcının kendi sürümünün araç klasörünü silmesin
#endif
    // yt-dlp (indirici) güncellemesi: YouTube sık değişir, güncellenmeyen yt-dlp birkaç hafta içinde indirememeye başlar.
    // "Güncellemeleri otomatik denetle" açıkken günde en fazla bir kez, açılıştan biraz sonra ve indirme yokken yapılır.
    // Karar ve başlatma ana iş parçacığında (WM_YT_REQUEST): indirme listesi yalnız orada güvenle okunur.
    if (ok && GetSettingInt(L"OtoGuncelle", 1) && GetSettingInt(L"YtdlpGuncellemeGunu", 0) != Today()) {
        Sleep(20000);                                            // açılış bitsin
        if (Online()) PostMessageW(g_hwnd, WM_YT_REQUEST, 1, 0);
    }
    return 0;
}

// arg: 0 elle (Seçenekler menüsü), 1 otomatik (günde bir kez, sessiz)
static DWORD WINAPI YtUpdateThread(LPVOID arg) {
    if (arg) VdBackgroundThread(IDLE_PRIORITY_CLASS);           // otomatik güncelleme bilgisayarı yormasın
    wchar_t exe[MAX_PATH], cmd[MAX_PATH + 16];
    PathJoin(exe, g_tools, L"yt-dlp.exe");
    wsprintfW(cmd, L"\"%s\" -U", exe);
    DWORD result = RunHidden(cmd, g_tools, 10 * 60000);   // ~20 MB: yavaş internette bir dakika yetmiyor, güncelleme hiç bitmiyordu
    g_updating = FALSE;
    PostMessageW(g_hwnd, WM_YT_RESULT, result, (LPARAM)arg);
    return 0;
}

// ---------- eski sürümlerin araç klasörlerini sil (her biri ~350 MB yer kaplıyordu) ----------
static DWORD WINAPI CleanOldVersions(LPVOID p) {
    (void)p;
    wchar_t base[MAX_PATH], pat[MAX_PATH], full[MAX_PATH];
    lstrcpynW(base, g_tools, MAX_PATH); { wchar_t *bs = wcsrchr(base, L'\\'); if (bs) *bs = 0; }
    PathJoin(pat, base, L"*");
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        // yalnızca "4.1.0" gibi eski sürüm klasörleri ve kullanılmayan "araclar-..." klasörleri
        BOOL verDir = fd.cFileName[0] >= L'0' && fd.cFileName[0] <= L'9' && wcschr(fd.cFileName, L'.');
        BOOL toolDir = !_wcsnicmp(fd.cFileName, L"araclar-", 8);
        if (!verDir && !toolDir) continue;
        { const wchar_t *cur = wcsrchr(g_tools, L'\\'); if (cur && !lstrcmpiW(fd.cFileName, cur + 1)) continue; }
        PathJoin(full, base, fd.cFileName);
        wchar_t from[MAX_PATH + 2]; memset(from, 0, sizeof(from)); lstrcpynW(from, full, MAX_PATH);
        SHFILEOPSTRUCTW op; memset(&op, 0, sizeof(op));
        op.wFunc = FO_DELETE; op.pFrom = from; op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
        SHFileOperationW(&op);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return 0;
}

// ---------- Başlat menüsü kısayolu (kurulumsuz program olduğu için her açılışta güncellenir) ----------
#include <shobjidl.h>
static void EnsureStartMenuShortcut(void) {
    wchar_t *progs = NULL, lnk[MAX_PATH], self[MAX_PATH], dir[MAX_PATH];
    if (FAILED(SHGetKnownFolderPath(&FOLDERID_Programs, 0, NULL, &progs))) return;
    PathJoin(lnk, progs, L"VideoDownloader.lnk");
    CoTaskMemFree(progs);
    GetModuleFileNameW(NULL, self, MAX_PATH);
    lstrcpynW(dir, self, MAX_PATH); { wchar_t *bs = wcsrchr(dir, L'\\'); if (bs) *bs = 0; }
    IShellLinkW *sl = NULL;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl))) return;
    // zaten doğru yeri gösteriyorsa dokunma
    IPersistFile *pf = NULL;
    if (SUCCEEDED(sl->lpVtbl->QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
        BOOL same = FALSE;
        if (FileExists(lnk) && SUCCEEDED(pf->lpVtbl->Load(pf, lnk, STGM_READ))) {
            wchar_t cur[MAX_PATH] = L"";
            sl->lpVtbl->GetPath(sl, cur, MAX_PATH, NULL, 0);
            same = !lstrcmpiW(cur, self);
        }
        if (!same) {
            sl->lpVtbl->SetPath(sl, self);
            sl->lpVtbl->SetWorkingDirectory(sl, dir);
            sl->lpVtbl->SetDescription(sl, TR(L"VideoDownloader - video indir, izle, kaydet, düzenle"));
            sl->lpVtbl->SetIconLocation(sl, self, 0);
            pf->lpVtbl->Save(pf, lnk, TRUE);
        }
        pf->lpVtbl->Release(pf);
    }
    sl->lpVtbl->Release(sl);
}

// ---------- ana pencere ----------
static int g_titleW = 0;
static void Layout(void) {
    if (!g_titleW) { HDC d = GetDC(g_hwnd); SelectObject(d, g_fBig); SIZE z; GetTextExtentPoint32W(d, L"VideoDownloader", 15, &z); ReleaseDC(g_hwnd, d); g_titleW = z.cx; }
    RECT cr; GetClientRect(g_hwnd, &cr);
    int w = cr.right, h = cr.bottom;
    int x = S(24) + S(28) + S(10) + g_titleW + S(28);
    HWND tabs[]={g_sec[0],g_sec[1],g_sec[2],g_sec[4],g_langBtn,g_sec[3]};
    int room=w-x-S(16)-5*S(4), total=0;
    for (int i=0;i<6;i++) total+=BtnFitWidth(tabs[i]);
    for (int i=0;i<6;i++) {
        int bw=BtnFitWidth(tabs[i]);
        if (total>room) bw=MulDiv(bw,room,total);
        if (i==4 && total<room) x+=room-total;
        MoveWindow(tabs[i],x,0,bw,S(60),TRUE);
        x+=bw+S(4);
    }
    GuideLayout(w, h);
    DlLayout(w);
    LibLayout(w, h);
    RecLayout(w, h);
    PhotosLayout(w,h);
    EdLayout(w, h);
    InvalidateRect(g_hwnd, NULL, FALSE);
}
void ShowSectionExt(int s);
static void ShowSection(int s) {
    g_secSel = s;
    for (int i = 0; i < 5; i++) BtnOn(g_sec[i], i == s);
    GuideShow(s == 3);
    DlShow(s == 0);
    LibShow(s == 0);
    RecShow(s == 1);
    PhotosShow(s==SEC_IMAGES);
    EdShow(s == 2);
    if (s == 0 && LibIsDirty()) LibRefresh();
    InvalidateRect(g_hwnd, NULL, FALSE);
}
static void Paint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc0 = BeginPaint(h, &ps);
    RECT cr; GetClientRect(h, &cr);
    HDC dc = CreateCompatibleDC(dc0);
    HBITMAP bm = CreateCompatibleBitmap(dc0, cr.right, cr.bottom);
    HGDIOBJ obm = SelectObject(dc, bm);
    FillRect(dc, &cr, g_brBg);
    SetBkMode(dc, TRANSPARENT);
    RECT hd = { 0, 0, cr.right, S(60) }; FillRectC(dc, &hd, C_HEAD);
    DrawLogo(dc, S(24), S(16), S(28));
    { RECT tr = { S(24) + S(38), 0, S(24) + S(38) + g_titleW + S(10), S(60) }; SelectObject(dc, g_fBig); SetTextColor(dc, C_WHITE); DrawTextW(dc, L"VideoDownloader", -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE); }
    { RECT vs = { S(24) + S(38) + g_titleW + S(14), S(22), S(24) + S(38) + g_titleW + S(15), S(38) }; FillRectC(dc, &vs, C_SEP); }
    RECT tb = { 0, S(60), cr.right, S(118) }; FillRectC(dc, &tb, C_PANEL);
    RECT tl = { 0, S(118), cr.right, S(119) }; FillRectC(dc, &tl, C_SEP);
    if (g_secSel == 0) LibPaint(dc, cr.right, cr.bottom);
    else if (g_secSel == 1) RecPaint(dc, cr.right, cr.bottom);
    else if (g_secSel == SEC_IMAGES) PhotosPaint(dc,cr.right,cr.bottom);
    else if (g_secSel == 2) EdPaint(dc, cr.right, cr.bottom);
    // durum çubuğu
    RECT sb = { 0, cr.bottom - S(32), cr.right, cr.bottom }; FillRectC(dc, &sb, C_HEAD);
    RECT st = sb; st.left += S(24); st.right -= S(24);
    SelectObject(dc, g_fSmall); SetTextColor(dc, C_GRAY);
    DrawTextW(dc, g_status, -1, &st, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    BitBlt(dc0, 0, 0, cr.right, cr.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, obm); DeleteObject(bm); DeleteDC(dc);
    EndPaint(h, &ps);
}

// dil menüsü: seçilince ayar kaydedilir, program yeni dille yeniden açılır
void LangRestart(void);
static void LangMenu(void) {
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < LangCount(); i++) AppendMenuW(m, MF_STRING | (i == LangCur() ? MF_CHECKED : 0), 1 + i, LangNative(i));
    RECT br; GetWindowRect(g_langBtn, &br);
    int c = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTALIGN, br.right, br.bottom, 0, g_hwnd, NULL);
    DestroyMenu(m);
    if (c < 1 || c - 1 == LangCur()) return;
    LangSet(c - 1);
    if (Msg(NULL, TR(L"Programın dili değiştirildi. Program şimdi yeniden başlatılsın mı?\n\n(Hayır dersen bir dahaki açılışta geçerli olur.)"), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    LangRestart();
}
void LangRestart(void) {
    wchar_t self[MAX_PATH], cmd[MAX_PATH + 32]; GetModuleFileNameW(NULL, self, MAX_PATH);
    wsprintfW(cmd, L"\"%s\" --yeniden", self);
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi;
    if (CreateProcessW(self, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); PostMessageW(g_hwnd, WM_CLOSE, 0, 0); }
}
// Windows bildirim alanı. Simge eklenemezse normal küçültme çalışmaya devam eder.
#define WM_VD_TRAY (WM_APP + 49)
static UINT taskbarCreated;
static BOOL trayReady;
static NOTIFYICONDATAW tray;

static void TrayAdd(HWND h) {
    tray.cbSize = sizeof(tray);
    tray.hWnd = h;
    tray.uID = 1;
    tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    tray.uCallbackMessage = WM_VD_TRAY;
    tray.hIcon = (HICON)GetClassLongPtrW(h, GCLP_HICON);
    lstrcpynW(tray.szTip, APP_NAME, ARRAYSIZE(tray.szTip));
    trayReady = Shell_NotifyIconW(NIM_ADD, &tray);
    if (!trayReady && !IsWindowVisible(h) && IsIconic(h)) ShowWindow(h, SW_RESTORE);
}

static void TrayOpen(HWND h) {
    if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    else if (!IsWindowVisible(h)) ShowWindow(h, SW_SHOW);
    SetForegroundWindow(GetLastActivePopup(h));
}

static void TrayMenu(HWND h) {
    if (!IsWindowEnabled(h)) { TrayOpen(h); return; }
    POINT p;
    if (!GetCursorPos(&p)) return;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    wchar_t label[128] = L"";
    if (!GetMenuStringW(GetSystemMenu(h, FALSE), SC_CLOSE, label, ARRAYSIZE(label), MF_BYCOMMAND))
        lstrcpyW(label, LangIsTr() ? L"Çıkış" : L"Exit");
    wchar_t *tab = wcschr(label, L'\t');
    if (tab) *tab = 0;
    AppendMenuW(menu, MF_STRING, 1, TR(L"GÖSTER"));
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, 2, label);
    SetMenuDefaultItem(menu, 1, FALSE);
    SetForegroundWindow(h);
    int choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                p.x, p.y, 0, h, NULL);
    DestroyMenu(menu);
    PostMessageW(h, WM_NULL, 0, 0);
    if (choice == 1 || choice == 2) TrayOpen(h);
    if (choice == 2) PostMessageW(h, WM_CLOSE, 0, 0);
}

// Pencere işaretleri: ikinci kez açılan program bunlara bakar
#define WND_CLOSING L"VDKapaniyor"
#define WND_VERSION L"VDSurum"
static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (taskbarCreated && m == taskbarCreated) { TrayAdd(h); return 0; }
    switch (m) {
    case WM_VD_TRAY:
        if (w == 1 && l == WM_LBUTTONUP) TrayOpen(h);
        else if (w == 1 && l == WM_RBUTTONUP) TrayMenu(h);
        return 0;
    case WM_CREATE:
        g_hwnd = h;
        SetPropW(h, WND_VERSION, (HANDLE)(INT_PTR)UpdVersion());
        g_sec[0] = Btn(h, TR(L"\uE8F1  Kitaplık"), ID_SEC0, 0, 0, 10, 10);
        g_sec[1] = Btn(h, TR(L"\uE7C8  Ekran kaydı"), ID_SEC1, 0, 0, 10, 10);
        g_sec[2] = Btn(h, TR(L"\uE70F  Editör"), ID_SEC2, 0, 0, 10, 10);
        AddTip(g_sec[0], TR(L"İndirme, indirilen videolar, oynatma listeleri ve kayıtlar"));
        AddTip(g_sec[1], TR(L"Ekranı ya da bir pencereyi sesli kaydet (Bandicam benzeri)"));
        AddTip(g_sec[2], TR(L"Videoları kes, birleştir, yazı/müzik/logo ekle ve dışa aktar"));
        g_sec[3] = Btn(h, TR(L"\uE897  Rehber"), ID_SEC3, 0, 0, 10, 10);
        AddTip(g_sec[3], TR(L"Programın her özelliğinin nasıl kullanıldığını anlatan rehber ve kısayollar"));
        { wchar_t lb[64]; wsprintfW(lb, L"\uE774  %s", LangNative(LangCur())); g_langBtn = Btn(h, lb, ID_LANG, 0, 0, 10, 10); BtnStyle(g_langBtn, BST_TAB, FALSE);
          AddTip(g_langBtn, LangIsTr() ? L"Programın dili (Language)" : TR(L"Programın dili")); }
        g_sec[4] = Btn(h, TR(L"\uEB9F  Görseller"), ID_IMAGES, 0, 0, 10, 10);
        for (int i = 0; i < 5; i++) BtnStyle(g_sec[i], BST_TAB, FALSE);
        BtnOn(g_sec[0], TRUE);
        DlCreateToolbar(h);
        LibCreate(h);
        RecCreate(h);
        PhotosCreate(h,g_trDirs);
        EdCreate(h);
        GuideCreate(h);
        taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        TrayAdd(h);
        {
            HANDLE t = CreateThread(NULL, 0, PrepareThread, NULL, 0, NULL);
            if (t) CloseHandle(t); else PostMessageW(h, WM_APP_READY, FALSE, 0);
        }
        return 0;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) {
            if (trayReady && taskbarCreated) ShowWindow(h, SW_HIDE);
        } else if (g_sec[0]) Layout();
        return 0;
    case WM_GETMINMAXINFO: { MINMAXINFO *mm = (MINMAXINFO *)l; mm->ptMinTrackSize.x = S(1000); mm->ptMinTrackSize.y = S(560); return 0; }
    case WM_PIC_READY: PhotosThumbnail(l); return 0;
    case WM_DROPFILES: PhotosDrop((HDROP)w); return 0;
    case WM_MEASUREITEM:
        if (PhotosMeasure((MEASUREITEMSTRUCT *)l)) return TRUE;
        if (LibMeasure((MEASUREITEMSTRUCT *)l)) return TRUE; break;
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT *d = (DRAWITEMSTRUCT *)l;
        if (PhotosDraw(d)) return TRUE;
        if (d->CtlType == ODT_LISTBOX) { LibDrawItem(d); return TRUE; }
        DrawButton(d); return TRUE;
    }
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_EDIT); return (LRESULT)g_brEdit;
    case WM_CTLCOLORLISTBOX: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_ROW); return (LRESULT)g_brRow;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: Paint(h); return 0;
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id >= ID_SEC0 && id <= ID_SEC3) { ShowSection(id - ID_SEC0); return 0; }
        if (id == ID_IMAGES) { ShowSection(SEC_IMAGES); return 0; }
        if (PhotosCommand(id,HIWORD(w))) return 0;
        if (id == ID_LANG) { LangMenu(); return 0; }
        if (DlCommand(id)) return 0;
        if (RecCommand(id)) return 0;
        if (EdCommand(id, HIWORD(w), (HWND)l)) return 0;
        LibCommand(id, HIWORD(w), (HWND)l);
        return 0;
    }
    case WM_APP_READY:
        g_ready = (BOOL)w;
        SetStatusText(g_ready ? TR(L"Hazır. Tarayıcıdan bir video bağlantısı kopyala ve \"Bağlantıyı Yapıştır\"a bas (ya da Ctrl+V).")
                              : g_prepErr[0] ? g_prepErr : TR(L"Program dosyaları hazırlanamadı. Antivirüs engellemiş olabilir; programı yeniden aç."));
        if (g_ready && g_njobs) LibRefresh();
        MetaKick();
        { static BOOL once = FALSE; if (!once) { once = TRUE; TestInit();
            if (g_ready) { ExtImportAsync(); DenoEnsure(); ColorFixAsync(); UpdAfterStart(g_updOld); }
            UpdSchedule(); } }
        return 0;
    case WM_APP_JOB: DlOnMessage(w, l); return 0;
    case WM_HOTKEY: RecOnHotkey((int)w); return 0;
    case WM_TIMER:
        if (w == 7) RecOnTimer(); else if (w == 9) EdOnTimer(); else if (w == 12) RecBufTick();
        else if (w == TIMER_UPDATE) UpdCheck(FALSE);
        else if (w == 11) { KillTimer(h, 11); if (LibIsDirty() && g_secSel == 0 && !IsIconic(h)) LibRefresh(); }
        return 0;
    case WM_APP_LIBDIRTY: LibOnDirty(); return 0;
    case WM_ED_MPV: EdOnMpv(); return 0;
    case WM_ED_EXPORT: EdOnExport(w, l); return 0;
    case WM_APP_SHRINK: ShrinkOnMsg(w, l); return 0;
    case WM_APP_PRO: ProOnMsg(w, l); return 0;
    case WM_APP_UPS: UpsOnMsg(w, l); return 0;
    case WM_APP_SUB: EdSubOnMsg(w, l); return 0;
    case WM_YT_REQUEST: {   // w: 0 elle, 1 otomatik
        // Recheck after the startup delay. The user may have opted out or updated manually.
        if (w && (!GetSettingInt(L"OtoGuncelle", 1) || GetSettingInt(L"YtdlpGuncellemeGunu", 0) == Today())) return 0;
        if (!g_ready || g_updating || DlActiveCount()) return 0;   // indirme sürüyorsa yt-dlp kullanımda: sonraki açılışa kalsın
        g_updating = TRUE;
        HANDLE worker = CreateThread(NULL, 0, YtUpdateThread, (LPVOID)w, 0, NULL);
        if (worker) { CloseHandle(worker); if (!w) SetStatusText(TR(L"İndirici güncelleniyor...")); }
        else { g_updating = FALSE; if (!w) SetStatusText(TR(L"Güncelleme denetlenemedi.")); }
        return 0;
    }
    case WM_YT_RESULT:
        if (w == 0) SaveSettingInt(L"YtdlpGuncellemeGunu", Today());
        if (!l) SetStatusText(w == 0 ? TR(L"yt-dlp güncel.") : TR(L"Güncelleme denetlenemedi."));
        return 0;
    case WM_UPD_CONSENT: return UpdConsent((BOOL)w);
    case WM_APP_UPD: UpdOnMsg(w, l); return 0;
    case WM_APP_HATA: if (w == 3) SacGoster(); else if (w == 2) HataOnPending((int)l); else HataOnMsg(w, l); return 0;
    case WM_APP_EXTROOT: ExtOnMessage(w, l); return 0;
    case WM_CLOSE:
        if (RecFinalizing()) { SetStatusText(TR(L"Kayıt dosyası hazırlanıyor...")); return 0; }
        if (RecBusy() && Msg(NULL, TR(L"Kayıt devam ediyor. Kaydı bitirip çıkmak istiyor musun?\n\n(Hayır dersen program açık kalır.)"), MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
        if (DlActiveCount() > 0 && Msg(NULL, TR(L"Devam eden indirmeler var. Yine de çıkılsın mı?\n\n(Sonra programı açıp \"DEVAM\" ile kaldığı yerden sürdürebilirsin.)"), MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
        if (EdBusy() && Msg(NULL, TR(L"Editörde dışa aktarma sürüyor. Yine de çıkılsın mı?"), MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
        if (!RecStopForExit()) return 0;
        SetPropW(h, WND_CLOSING, (HANDLE)1);
        ShowWindow(h, SW_HIDE);   // pencere hemen kaybolsun; kapanış işleri arkada sürer (kapanırken donma hissi olmasın)
        DestroyWindow(h);
        return 0;
    case WM_APP_META: LibOnMeta(); return 0;
    case WM_APP_OFFLINE:
        SetStatusText(TR(L"İnternete bağlı değilsin. İndirdiğin videoları yine de izleyebilirsin."));
        Msg(NULL, TR(L"İnternete bağlı değilsin.\n\nYeni video veya oynatma listesi indirmek için internete bağlan.\n"
                  L"Daha önce indirdiğin videoları internetsiz izleyebilirsin."), MB_ICONWARNING);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) != WA_INACTIVE && g_secSel == 0) {
            DWORD pid = 0; if (l) GetWindowThreadProcessId((HWND)l, &pid);
            if (pid != GetCurrentProcessId() && LibIsDirty()) LibRefresh();   // yalnızca klasörlerde değişiklik olduysa tara
        }
        return 0;
    case WM_DESTROY:
        SetPropW(h, WND_CLOSING, (HANDLE)1);
        PhotosDestroy();
        if (trayReady) Shell_NotifyIconW(NIM_DELETE, &tray);
        trayReady = FALSE;
        DlStopAll();
        ShrinkStopForExit(); UpsCancel();   // yarım kalan küçültme bir sonraki açılışta kaldığı yerden sürer
        EdShutdown();          // oynatıcı ayrı bir süreç: ana program kapansa da açık kalır
        MetaSaveSoon(); MetaSaveNow();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static int CALLBACK FontEnum(const LOGFONTW *lf, const TEXTMETRICW *tm, DWORD t, LPARAM p) { (void)lf; (void)tm; (void)t; *(int *)p = 1; return 0; }
static BOOL FontExists(const wchar_t *name) {
    HDC dc = GetDC(NULL); LOGFONTW lf; memset(&lf, 0, sizeof(lf)); lf.lfCharSet = DEFAULT_CHARSET; lstrcpynW(lf.lfFaceName, name, LF_FACESIZE);
    int found = 0; EnumFontFamiliesExW(dc, &lf, FontEnum, (LPARAM)&found, 0); ReleaseDC(NULL, dc); return found;
}
static const wchar_t *g_face = L"Segoe UI";
static HFONT MkFontF(const wchar_t *face, int px, int weight) {
    return CreateFontW(-S(px), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
}
static HFONT MkFont(int px, int weight) { return MkFontF(g_face, px, weight); }

// DLL yerleştirme saldırısına karşı: program İndirilenler klasöründen çalıştığı için oraya bırakılmış sahte bir
// "winmm.dll"/"dwmapi.dll" vb. yüklenmesin. Windows'a, programın kendi DLL'lerini yalnızca System32'den almasını söyler.
const IMAGE_LOAD_CONFIG_DIRECTORY64 _load_config_used = { .Size = sizeof(IMAGE_LOAD_CONFIG_DIRECTORY64), .DependentLoadFlags = 0x800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */ };
static void SafeDllSearch(void) {
    // Sonradan yüklenen DLL'ler de program klasöründen (İndirilenler) ve çalışma klasöründen aranmasın;
    // yalnız System32 ve programın kendi araç klasörleri (AddDllDirectory/SetDllDirectory ile eklenenler).
    SetDllDirectoryW(L"");
    SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT);
    typedef BOOL (WINAPI *SDDD)(DWORD);
    SDDD f = (SDDD)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetDefaultDllDirectories");
    if (f) f(0x00000800 /* SYSTEM32 */ | 0x00000400 /* USER_DIRS */);
}
int WINAPI WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmdl, int show) {
    (void)prev; (void)cmdl;
    SafeDllSearch();
    // Windows'un "Bozuk Görüntü"/"DLL bulunamadı" gibi sistem pencereleri çıkmasın: hatayı program kendisi açıklar.
    // Başlatılan araçlar (yt-dlp, ffmpeg) bu ayarı devralır.
    SetErrorMode(SetErrorMode(0) | SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    // bağımsız oynatıcı süreci: VideoDownloader.exe --oynat <liste dosyası>
    int argc = 0; wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const wchar_t *playList = NULL;
    for (int i = 1; argv && i + 1 < argc; i++) if (!lstrcmpiW(argv[i], L"--oynat")) playList = argv[i + 1];
    for (int i = 1; argv && i + 1 < argc; i++) if (!lstrcmpiW(argv[i], L"--guncellendi")) lstrcpynW(g_updOld, argv[i + 1], MAX_PATH);
    BOOL restart = FALSE;
    for (int i = 1; argv && i < argc; i++) if (!lstrcmpiW(argv[i], L"--yeniden")) restart = TRUE;
    // çöken programın başlattığı rapor süreci: VideoDownloader.exe --hata <rapor>
    for (int i = 1; argv && i + 1 < argc; i++) if (!lstrcmpiW(argv[i], L"--hata")) {
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        SetProcessDPIAware();
        wchar_t *la = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) { wsprintfW(g_ini, L"%s\\VideoDownloader\\ayarlar.ini", la); CoTaskMemFree(la); }
        LangInit();
        HataInit(2);
        int rc = HataRaporuMain(argv[i + 1]);
        LocalFree(argv);
        return rc;
    }
    HataInit(playList ? 1 : 0);
#ifdef VD_TEST
    const wchar_t *mxName = L"VideoDownloader_TekKopya_Test";   // test sürümü kullanıcının açık programının yanında çalışabilsin
#else
    const wchar_t *mxName = L"VideoDownloader_TekKopya";
#endif
    if ((g_updOld[0] || restart) && !playList) UpdWaitOld(mxName);   // güncelleme/dil değişikliği: eski pencere kapanana kadar bekle   // güncellemeden sonra: eski sürüm kapanana kadar bekle
    HANDLE mx = playList ? NULL : CreateMutexW(NULL, TRUE, mxName);
    BOOL asked = g_updOld[0] || restart;   // eskisi zaten kapanıyor
    for (int i = 0; mx && GetLastError() == ERROR_ALREADY_EXISTS; i++) {
        // Açık pencere varsa onu göster. Pencere yoksa ya da kapanıyorsa bekle: eskiden program sessizce hiç açılmıyordu.
        HWND ex = FindWindowW(L"VideoDownloaderWnd", NULL);
        if (ex && !GetPropW(ex, WND_CLOSING)) {
            BOOL old = FALSE;
#ifndef VD_TEST
            old = (int)(INT_PTR)GetPropW(ex, WND_VERSION) < UpdVersion();   // işareti olmayan pencere 6.5.2 ya da daha eski
#endif
            if (!old || i >= 200) { TrayOpen(ex); return 0; }
            if (!asked) { asked = TRUE; TrayOpen(ex); PostMessageW(ex, WM_CLOSE, 0, 0); }   // eski sürüm açık kalmış: kapanınca yenisi açılsın
        } else if (i >= 200) return 0;
        CloseHandle(mx); Sleep(200);
        mx = CreateMutexW(NULL, TRUE, mxName);
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    SetProcessDPIAware();
    HDC sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) / 96.0;
    ReleaseDC(NULL, sdc);
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
    SetEnvironmentVariableW(L"PYTHONUTF8", L"1");

    wchar_t *p = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &p))) {
        { wchar_t self[MAX_PATH]; long long po = 0, pl = 0; GetModuleFileNameW(NULL, self, MAX_PATH);
          if (!UpdOwnPayload(self, &po, &pl)) pl = PAKET_BOYUT;
          wsprintfW(g_tools, L"%s\\VideoDownloader\\araclar-%I64d", p, pl); }   // araç paketi aynı kaldıkça güncellemelerde yeniden çıkarılmaz
        wsprintfW(g_ini, L"%s\\VideoDownloader\\ayarlar.ini", p);
        wchar_t d[MAX_PATH]; wsprintfW(d, L"%s\\VideoDownloader", p); SHCreateDirectoryExW(NULL, d, NULL);
        CoTaskMemFree(p);
    }
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Videos, 0, NULL, &p))) { wsprintfW(g_root, L"%s\\VideoDownloader", p); CoTaskMemFree(p); }
    if (!playList) IniToUnicode();
    LangInit();
    ThemeInit();
    lstrcpynW(g_status, TR(L"Hazırlanıyor, lütfen bekleyin..."), 512);
    ChooseDirNames();
    PathJoin(g_dirP, g_root, DirName(3));
    PathJoin(g_dirE, g_root, DirName(4));
    if (!playList) { SHCreateDirectoryExW(NULL, g_dirP, NULL); SHCreateDirectoryExW(NULL, g_dirE, NULL); }
    // indirilmiş ama henüz geçilmemiş yeni sürüm varsa doğrudan onu aç
    if (!playList && !g_updOld[0] && UpdSwitchPending()) { if (mx) CloseHandle(mx); LocalFree(argv); return 0; }
    if (!playList) {
        ApplySettings();
        EnsureStartMenuShortcut();
        MetaInit();
        ShrinkInit();
        ExtInitFast();
        DlInit();
    }

    if (LangFont() && FontExists(LangFont())) g_face = LangFont();   // Çince/Japonca/Korece/Hintçe/Arapça için uygun yazı tipi
    else if (FontExists(L"Segoe UI Variable Text")) g_face = L"Segoe UI Variable Text";
    const wchar_t *iconFace = FontExists(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    g_fTitle = MkFont(22, FW_SEMIBOLD);
    g_fBig = MkFont(15, FW_SEMIBOLD);
    g_fSemi = MkFont(14, FW_SEMIBOLD);
    g_fNorm = MkFont(14, FW_NORMAL);
    g_fSmall = MkFont(13, FW_NORMAL);
    g_fTiny = MkFont(12, FW_NORMAL);
    g_fIcon = MkFontF(iconFace, 15, FW_NORMAL);
    g_fIconBig = MkFontF(iconFace, 22, FW_NORMAL);
    g_brBg = CreateSolidBrush(C_BG);
    g_brPanel = CreateSolidBrush(C_PANEL);
    g_brWhite = CreateSolidBrush(C_WHITE);
    g_brEdit = CreateSolidBrush(C_EDIT);
    g_brRow = CreateSolidBrush(C_ROW);
    if (playList) {   // yalnızca oynatıcı: ana pencere yok, ana program kapansa da çalışır
        g_ready = TRUE;
        int rc = PlayerProcessMain(playList);
        LocalFree(argv);
        return rc;
    }
    LocalFree(argv);

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = WndProc; wc.hInstance = hi;
    wc.lpszClassName = L"VideoDownloaderWnd";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = g_brBg;
    wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
    RegisterClassW(&wc);

    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int ww = S(1240), wh = S(820);
    if (ww > wa.right - wa.left) ww = wa.right - wa.left;
    if (wh > wa.bottom - wa.top) wh = wa.bottom - wa.top;
    HWND h = CreateWindowW(L"VideoDownloaderWnd", APP_NAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                           wa.left + (wa.right - wa.left - ww) / 2, wa.top + (wa.bottom - wa.top - wh) / 2, ww, wh, NULL, NULL, hi, NULL);
    BOOL dark = TRUE;
    DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));
    Layout();
    ShowWindow(h, show);
    UpdateWindow(h);
    LibRefresh();
    LibWatchStart();
    SetTimer(h, 1, 2000, NULL);
    HataIzle(h);          // ana pencere 12 sn yanıt vermezse donma raporu
    HataBekleyenler();    // önceki oturumlardan gönderilmemiş raporlar (40 sn sonra)

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (PlayerHandleKey(&msg)) continue;
        if (msg.message == WM_KEYDOWN && GetKeyState(VK_CONTROL) < 0 && msg.wParam == 'V' && g_secSel == 0) {
            wchar_t cls[32]; GetClassNameW(msg.hwnd, cls, 32);
            if (lstrcmpiW(cls, L"Edit") && (msg.hwnd == g_hwnd || IsChild(g_hwnd, msg.hwnd))) { DlPasteAndGo(); continue; }
        }
        if (LibHandleKey(&msg)) continue;
        if (g_secSel == SEC_IMAGES && PhotosKey(&msg)) continue;
        if (g_secSel == 2 && EdHandleKey(&msg)) continue;
        if (msg.message == WM_TIMER && msg.hwnd == h && msg.wParam == 1) { MetaSaveNow(); continue; }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

void ShowSectionExt(int s) { ShowSection(s); }
