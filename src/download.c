// VideoDownloader - indirme kuyruğu ve araç çubuğu
#include "common.h"
#include "ui.h"
#include <commdlg.h>

enum { ID_PASTEGO = 500, ID_D_SCOPE, ID_D_FMT, ID_D_Q, ID_D_SUB, ID_D_DIR, ID_D_OPT };
Job *g_jobs[64];
int g_njobs = 0;
static HWND D_paste, D_scope, D_fmt, D_q, D_sub, D_dir, D_opt;
static int D_scopeV = 0, D_fmtV = 0, D_qV = 3, D_subV = 0;
static int D_shrink = 1, D_uyum = 0, D_sb = 0, D_cookie = 0, D_par = 2;   // seçenekler: indirince küçült, SponsorBlock, tarayıcı oturumu, aynı anda indirme
// 0: kapalı, 1: kullanıcı tarayıcıları da seçti, 2: yalnızca uygulamaya verilen oturum
static void UseAppSession(void) {
    if (!D_cookie) {
        D_cookie = 2;
        SaveSettingInt(L"TarayiciOturumu", D_cookie);
    }
}
static void SaveJobs(void) {
    if (!QueueSave()) SetStatusText(TR(L"Dosya yazılamadı."));
}
static int D_nact = 0, D_nextId = 1;
static wchar_t D_dest[MAX_PATH];   // indirmelerin doğrudan gideceği oynatma listesinin adı (boş: Videolar klasörü)
static BOOL DestDir(wchar_t *out) {
    if (!D_dest[0] || wcslen(g_dirP) + wcslen(D_dest) + 2 > MAX_PATH) return FALSE;
    PathJoin(out, g_dirP, D_dest);
    return TRUE;
}
static void SetDest(const wchar_t *name) { lstrcpynW(D_dest, name ? name : L"", MAX_PATH); SaveSetting(L"IndirmeListesi", D_dest); }
static void UpdateLabels(void);
void DlCheckDestination(void) {
    wchar_t dir[MAX_PATH];
    if (D_dest[0] && (!DestDir(dir) || !DirExists(dir))) { SetDest(NULL); UpdateLabels(); }
}
// kitaplıkta bir liste yeniden adlandırılınca hedef de onu izlesin
void DlPlaylistRenamed(const wchar_t *from, const wchar_t *to) {
    wchar_t cur[MAX_PATH];
    if (DestDir(cur) && !lstrcmpiW(cur, from)) { const wchar_t *bs = wcsrchr(to, L'\\'); SetDest(bs ? bs + 1 : to); UpdateLabels(); }
    for (int i = 0; i < g_njobs; i++) if (!g_jobs[i]->running && !lstrcmpiW(g_jobs[i]->dest, from)) lstrcpynW(g_jobs[i]->dest, to, MAX_PATH);
    SaveJobs();
}
static BOOL D_loginAsk = FALSE;
static BOOL IsYouTube(const wchar_t *u) {
    const wchar_t *host=wcsstr(u,L"://");
    if (!host) return FALSE;
    host+=3;
    size_t authority=wcscspn(host,L"/?#");
    if (wmemchr(host,L'@',authority)) return FALSE;
    size_t n=wcscspn(host,L":/?#");
    if (n && host[n-1]==L'.') --n;
    const wchar_t *domains[]={L"youtube.com",L"youtu.be",L"youtube-nocookie.com"};
    for (int i=0;i<3;i++) {
        size_t len=wcslen(domains[i]);
        if (n>=len && (n==len || host[n-len-1]==L'.') && !_wcsnicmp(host+n-len,domains[i],len)) return TRUE;
    }
    return FALSE;
}
// 0 = no non-empty list id, 1 = video in a playlist, 2 = playlist page.
// Match complete parameters before the fragment, regardless of their order.
static int YouTubeList(const wchar_t *url) {
    const wchar_t *host=wcsstr(url,L"://");
    if (!host) return 0;
    host+=3;
    const wchar_t *path=host+wcscspn(host,L"/?#");
    const wchar_t *query=path+wcscspn(path,L"?#");
    if (*query!=L'?') return 0;
    size_t len=(size_t)(query-path);
    if (len && path[len-1]==L'/') --len;
    BOOL listPage=len==9 && !wcsncmp(path,L"/playlist",9);
    const wchar_t *p=query;
    do {
        p++;
        size_t size=wcscspn(p,L"&#");
        if (size>5 && !wcsncmp(p,L"list=",5)) return listPage ? 2 : 1;
        p+=size;
    } while (*p==L'&');
    return 0;
}
static BOOL ConnectionError(const wchar_t *s) {
    return wcsstr(s,L"getaddrinfo") || wcsstr(s,L"timed out") || wcsstr(s,L"name resolution") ||
        wcsstr(s,L"unable to resolve") || wcsstr(s,L"could not resolve host") ||
        wcsstr(s,L"connection reset") || wcsstr(s,L"connection refused") || wcsstr(s,L"network is unreachable");
}

static const wchar_t *QNAMES[9] = { L"En iyi", L"4K (2160p)", L"2K (1440p)", L"1080p", L"720p", L"480p", L"360p", L"240p", L"144p" };
static const int QH[9] = { 0, 2160, 1440, 1080, 720, 480, 360, 240, 144 };
// altyazı seçenekleri: 1 = arayüz dili, 2 = İngilizce, 3 = ikisi (arayüz İngilizceyse yalnız 0/1)
static BOOL SubEn(void) { return !lstrcmpW(LangCode(LangCur()), L"en"); }
static int SubCount(void) { return SubEn() ? 2 : 4; }
static const wchar_t *SubName(int i) {
    static wchar_t both[96];
    if (i <= 0) return TR(L"Yok");
    if (i == 1) return LangIsTr() ? L"Türkçe" : LangNative(LangCur());
    if (i == 2) return TR(L"İngilizce");
    _snwprintf(both, 95, L"%ls + %ls", LangIsTr() ? L"Türkçe" : LangNative(LangCur()), TR(L"İngilizce")); both[95] = 0;
    return both;
}

static void UpdateLabels(void) {
    wchar_t t[300];
    wsprintfW(t, TR(L"Tür:  %s  ▾"), D_scopeV ? TR(L"Oynatma listesi") : TR(L"Tek video")); SetWindowTextW(D_scope, t);
    wsprintfW(t, TR(L"Biçim:  %s  ▾"), D_fmtV ? TR(L"Ses (MP3)") : TR(L"Video (MP4)")); SetWindowTextW(D_fmt, t);
    wsprintfW(t, TR(L"Kalite:  %s  ▾"), TR(QNAMES[D_qV])); SetWindowTextW(D_q, t);
    if (D_subV >= SubCount()) D_subV = 1;
    wsprintfW(t, TR(L"Altyazı:  %s  ▾"), SubName(D_subV)); SetWindowTextW(D_sub, t);
    wchar_t dd[MAX_PATH];
    if (D_dest[0] && (!DestDir(dd) || !DirExists(dd))) SetDest(NULL);
    if (D_dest[0]) wsprintfW(t, TR(L"Listeye indir:  %.60s  ▾"), D_dest);
    else { const wchar_t *bs = wcsrchr(g_dirV, L'\\'); wsprintfW(t, TR(L"Kayıt yeri:  %.60s  ▾"), bs ? bs + 1 : g_dirV); }
    SetWindowTextW(D_dir, t);
    if (g_hwnd) { RECT cr; GetClientRect(g_hwnd, &cr); if (cr.right) DlLayout(cr.right); }
    EnableWindow(D_q, !D_fmtV); EnableWindow(D_sub, !D_fmtV);
    InvalidateRect(D_scope, NULL, FALSE); InvalidateRect(D_fmt, NULL, FALSE); InvalidateRect(D_q, NULL, FALSE);
    InvalidateRect(D_sub, NULL, FALSE); InvalidateRect(D_dir, NULL, FALSE);
    if (D_opt) { SetWindowTextW(D_opt, TR(L"Seçenekler  ▾")); InvalidateRect(D_opt, NULL, FALSE); }
}
void DlInit(void) {
    D_scopeV = GetSettingInt(L"Kapsam", 0); D_fmtV = GetSettingInt(L"Bicim", 0);
    D_qV = GetSettingInt(L"Kalite", 3); D_subV = GetSettingInt(L"Altyazi", 0);
    if (D_qV < 0 || D_qV > 8) D_qV = 3;
    if (D_subV < 0 || D_subV > 3) D_subV = 0;
    D_shrink = GetSettingInt(L"IndirKucult2", 0);   // 5.9.7: varsayılan kapalı (siteden gelen video zaten sıkıştırılmış; yeniden sıkıştırmak görüntüyü bozar)
    D_uyum = GetSettingInt(L"IndirUyum", 0); D_sb = GetSettingInt(L"SponsorBlock", 0);
    SessionInit();
    QueueLoad(&D_nextId);
    D_scopeV=!!D_scopeV; D_fmtV=!!D_fmtV;
    D_cookie = GetSettingInt(L"TarayiciOturumu", 0); D_par = GetSettingInt(L"AyniAndaIndirme", 2);
    if (D_par < 1 || D_par > 4) D_par = 2;
    GetPrivateProfileStringW(L"Ayarlar", L"IndirmeListesi", L"", D_dest, MAX_PATH, g_ini);
    SanitizeName(D_dest);
}
void DlCreateToolbar(HWND h) {
    D_paste = Btn(h, TR(L"\uE77F  Bağlantıyı yapıştır"), ID_PASTEGO, 0, 0, 10, 10); BtnStyle(D_paste, BST_GREEN, TRUE);
    D_scope = Btn(h, L"", ID_D_SCOPE, 0, 0, 10, 10); BtnStyle(D_scope, BST_DROP, TRUE);
    D_fmt = Btn(h, L"", ID_D_FMT, 0, 0, 10, 10); BtnStyle(D_fmt, BST_DROP, TRUE);
    D_q = Btn(h, L"", ID_D_Q, 0, 0, 10, 10); BtnStyle(D_q, BST_DROP, TRUE);
    D_sub = Btn(h, L"", ID_D_SUB, 0, 0, 10, 10); BtnStyle(D_sub, BST_DROP, TRUE);
    D_dir = Btn(h, L"", ID_D_DIR, 0, 0, 10, 10); BtnStyle(D_dir, BST_DROP, TRUE);
    D_opt = Btn(h, L"", ID_D_OPT, 0, 0, 10, 10); BtnStyle(D_opt, BST_DROP, TRUE);
    AddTip(D_paste, TR(L"Tarayıcıda kopyaladığın video bağlantısını indirir: YouTube, Instagram, TikTok, X, Facebook, Twitch, Vimeo ve 1800'den fazla site; tanınmayan sitelerde video program içi tarayıcıyla yakalanır (Ctrl+V)"));
    DlShow(TRUE);
    AddTip(D_opt, TR(L"İndirince küçültme, reklam bölümlerini çıkarma, giriş isteyen siteler, aynı anda kaç indirme"));
    AddTip(D_scope, TR(L"Bağlantı bir listedeyse: yalnızca bu video mu, bütün oynatma listesi mi"));
    AddTip(D_fmt, TR(L"Video (MP4) ya da yalnızca ses (MP3)"));
    AddTip(D_q, TR(L"En iyi: videonun en yüksek çözünürlüğü ve 60 fps. Düşük seçim daha küçük dosya demek"));
    AddTip(D_sub, TR(L"Varsa Türkçe ve/veya İngilizce altyazıyı da indir"));
    AddTip(D_dir, TR(L"İndirilen dosyaların kaydedileceği klasör ya da doğrudan indirilecek oynatma listesi"));
    UpdateLabels();
}
void DlLayout(int w) {
    int y = S(67), x = S(24);
    MoveWindow(D_paste, x, y, S(218), S(44), TRUE); x += S(218) + S(18);
    HWND hs[6] = { D_scope, D_fmt, D_q, D_sub, D_dir, D_opt };
    int ws[6], tot = 0;
    for (int i = 0; i < 6; i++) { if (!ToolbarVisible(i)) continue; ws[i] = BtnFitWidth(hs[i]); tot += ws[i] + S(4); }
    int avail = w - S(24) - x;
    double k = tot > avail ? (double)avail / tot : 1.0;
    for (int i = 0; i < 6; i++) { if (!ToolbarVisible(i)) continue; int bw = (int)(ws[i] * k); MoveWindow(hs[i], x, y + S(4), bw, S(36), TRUE); x += bw + (int)(S(4) * k); }
}
void DlShow(BOOL show) {
    HWND hs[7] = { D_paste, D_scope, D_fmt, D_q, D_sub, D_dir, D_opt };
    for (int i = 0; i < 7; i++) ShowWindow(hs[i], show && ToolbarVisible(i-1) ? SW_SHOW : SW_HIDE);
}
static void StartNext(void);
static void RemoveJob(Job *j);
static BOOL CatchJob(Job *j);
static int PopupAt(HWND btn, HMENU m) {
    RECT br; GetWindowRect(btn, &br);
    int c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL);
    DestroyMenu(m);
    return c;
}
BOOL DlCommand(int id) {
    HMENU m; int c;
    switch (id) {
    case ID_PASTEGO: DlPasteAndGo(); return TRUE;
    case ID_D_SCOPE:
        m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (D_scopeV == 0 ? MF_CHECKED : 0), 1, TR(L"Tek video  (linkte liste olsa bile sadece o video)"));
        AppendMenuW(m, MF_STRING | (D_scopeV == 1 ? MF_CHECKED : 0), 2, TR(L"Oynatma listesi  (listenin tamamı)"));
        c = PopupAt(D_scope, m);
        if (c) { D_scopeV = c - 1; SaveSettingInt(L"Kapsam", D_scopeV); UpdateLabels(); }
        return TRUE;
    case ID_D_FMT:
        m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (D_fmtV == 0 ? MF_CHECKED : 0), 1, TR(L"Video (MP4)"));
        AppendMenuW(m, MF_STRING | (D_fmtV == 1 ? MF_CHECKED : 0), 2, TR(L"Sadece ses (MP3)"));
        c = PopupAt(D_fmt, m);
        if (c) { D_fmtV = c - 1; SaveSettingInt(L"Bicim", D_fmtV); UpdateLabels(); }
        return TRUE;
    case ID_D_Q:
        m = CreatePopupMenu();
        for (int i = 0; i < 9; i++) AppendMenuW(m, MF_STRING | (D_qV == i ? MF_CHECKED : 0), i + 1, TR(QNAMES[i]));
        c = PopupAt(D_q, m);
        if (c) { D_qV = c - 1; SaveSettingInt(L"Kalite", D_qV); UpdateLabels(); }
        return TRUE;
    case ID_D_SUB:
        m = CreatePopupMenu();
        for (int i = 0; i < SubCount(); i++) AppendMenuW(m, MF_STRING | (D_subV == i ? MF_CHECKED : 0), i + 1, SubName(i));
        c = PopupAt(D_sub, m);
        if (c) { D_subV = c - 1; SaveSettingInt(L"Altyazi", D_subV); UpdateLabels(); }
        return TRUE;
    case ID_D_OPT:
        m = CreatePopupMenu();
        AppearanceMenu(m);
        AppendMenuW(m, MF_STRING | (D_shrink ? MF_CHECKED : 0) | (DlCompat() ? MF_GRAYED : 0), 1, DlCompat() ? TR(L"İndirince küçült (uyumlu biçimde kapalı: AV1 bu bilgisayarda/başkasında açılmayabilir)") : TR(L"İndirince küçült – en küçük dosya (AV1, arka planda; zaten verimli olanlara dokunmaz)"));
        {
            HMENU u = CreatePopupMenu();
            AppendMenuW(u, MF_STRING | (D_uyum == 0 ? MF_CHECKED : 0), 21, SysCodec(1) ? TR(L"Otomatik (bu bilgisayar AV1 açabiliyor: en küçük dosya)") : TR(L"Otomatik (bu bilgisayar AV1 açamıyor: her yerde açılan H.264)"));
            AppendMenuW(u, MF_STRING | (D_uyum == 1 ? MF_CHECKED : 0), 22, TR(L"Her bilgisayarda açılsın (H.264 + AAC, başkalarına göndereceksen)"));
            AppendMenuW(u, MF_STRING | (D_uyum == 2 ? MF_CHECKED : 0), 23, TR(L"Her zaman en küçük (AV1; bazı bilgisayarlarda eklenti ister)"));
            if (!SysCodec(1)) { AppendMenuW(u, MF_SEPARATOR, 0, NULL); AppendMenuW(u, MF_STRING, 24, TR(L"Windows'a ücretsiz AV1 desteği ekle (Microsoft Store)...")); }
            AppendMenuW(m, MF_POPUP, (UINT_PTR)u, TR(L"Video biçimi"));
        }
        AppendMenuW(m, MF_STRING | (D_sb ? MF_CHECKED : 0), 2, TR(L"YouTube: sponsor/reklam bölümlerini videodan çıkar (SponsorBlock)"));
        AppendMenuW(m, MF_STRING | (D_cookie == 1 ? MF_CHECKED : 0), 3, TR(L"Giriş isteyen sitelerde kayıtlı oturumu kullan (program içi giriş, Firefox, Edge, Chrome)"));
        AppendMenuW(m, MF_STRING, 4, TR(L"Siteye giriş yap (program içi tarayıcı)..."));
        AppendMenuW(m, MF_STRING, 5, TR(L"Oturum dosyası yükle (cookies.txt)..."));
        AppendMenuW(m, MF_STRING, 7, TR(L"Videoyu sayfadan yakala (program içi tarayıcı)..."));
        { wchar_t cf[MAX_PATH]; LoginPaths(NULL, cf); AppendMenuW(m, MF_STRING | (FileExists(cf) ? 0 : MF_GRAYED), 6, TR(L"Kayıtlı girişleri unut")); }
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        for (int i = 1; i <= 4; i++) { wchar_t t[200]; wsprintfW(t, i == 1 ? TR(L"Aynı anda 1 indirme (sırayla)") : TR(L"Aynı anda %d indirme"), i); AppendMenuW(m, MF_STRING | (D_par == i ? MF_CHECKED : 0), 10 + i, t); }
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        AppendMenuW(m, MF_STRING | (GetSettingInt(L"OtoGuncelle", 1) ? MF_CHECKED : 0) | (UpdAvailable() ? 0 : MF_GRAYED), 30, TR(L"Güncellemeleri otomatik denetle"));
        { wchar_t t[256]; wsprintfW(t, TR(L"Güncellemeleri şimdi denetle  (kurulu sürüm: %s)"), APP_VERSION); AppendMenuW(m, MF_STRING | (UpdAvailable() ? 0 : MF_GRAYED), 31, t); }
        AppendMenuW(m, MF_STRING | (g_ready && !g_updating && !DlActiveCount() ? MF_ENABLED : MF_GRAYED),
                    32, TR(L"yt-dlp güncellemelerini denetle ve yükle"));
        HataMenu(m, 40);
        c = PopupAt(D_opt, m);
        if (AppearanceChoose(c)) return TRUE;
        if (HataMenuSec(c, 40)) return TRUE;
        if (c == 1) { D_shrink = !D_shrink; SaveSettingInt(L"IndirKucult2", D_shrink); }
        else if (c >= 21 && c <= 23) { D_uyum = c - 21; SaveSettingInt(L"IndirUyum", D_uyum); }
        else if (c == 30) { SaveSettingInt(L"OtoGuncelle", !GetSettingInt(L"OtoGuncelle", 1)); UpdSchedule(); }
        else if (c == 31) UpdCheck(TRUE);
        else if (c == 32) SendMessageW(g_hwnd, WM_YT_REQUEST, 0, 0);
        else if (c == 24) ShellExecuteW(g_hwnd, L"open", L"ms-windows-store://pdp/?ProductId=9MVZQVXJBQ9V", NULL, NULL, SW_SHOWNORMAL);
        else if (c == 2) { D_sb = !D_sb; SaveSettingInt(L"SponsorBlock", D_sb); }
        else if (c == 3) { D_cookie = D_cookie == 1 ? 0 : 1; SaveSettingInt(L"TarayiciOturumu", D_cookie); }
        else if (c == 4) {
            wchar_t u[2048] = L"";
            if (OpenClipboard(g_hwnd)) { HANDLE hc = GetClipboardData(CF_UNICODETEXT); if (hc) { wchar_t *t = (wchar_t *)GlobalLock(hc); if (t) { if (!wcsncmp(t, L"http", 4)) lstrcpynW(u, t, 2048); GlobalUnlock(hc); } } CloseClipboard(); }
            for (wchar_t *q = u; *q; q++) if (*q == L'\r' || *q == L'\n' || *q == L' ') { *q = 0; break; }
            int n = LoginWindow(u);
            if (n > 0) { UseAppSession(); SetStatusText(TR(L"Giriş kaydedildi. Giriş isteyen videolar artık bu oturumla indirilecek.")); }
        }
        else if (c == 7) {
            wchar_t u[2048] = L"";
            if (OpenClipboard(g_hwnd)) { HANDLE hc = GetClipboardData(CF_UNICODETEXT); if (hc) { wchar_t *t = (wchar_t *)GlobalLock(hc); if (t) { if (!wcsncmp(t, L"http", 4)) lstrcpynW(u, t, 2048); GlobalUnlock(hc); } } CloseClipboard(); }
            for (wchar_t *q = u; *q; q++) if (*q == L'\r' || *q == L'\n' || *q == L' ') { *q = 0; break; }
            if (g_njobs >= 64) return TRUE;
            Job *j = (Job *)calloc(1, sizeof(Job));
            if (!j) return TRUE;
            lstrcpynW(j->url, UrlOk(u) ? u : L"https://www.google.com", 2048);
            j->audio = D_fmtV; j->quality = D_qV; j->subs = D_fmtV ? 0 : D_subV;
            j->id = D_nextId++; j->state = 3; j->errKind = 3;
            DlCheckDestination();
            DestDir(j->dest);
            SHCreateDirectoryExW(NULL, g_dirV, NULL); SHCreateDirectoryExW(NULL, g_dirA, NULL);
            g_jobs[g_njobs++] = j;
            if (!CatchJob(j)) { RemoveJob(j); LibRefresh(); }
        }
        else if (c == 5) {
            wchar_t f[MAX_PATH] = L""; OPENFILENAMEW of = { sizeof(of) }; of.hwndOwner = g_hwnd; of.lpstrFile = f; of.nMaxFile = MAX_PATH;
            of.lpstrFilter = TR(L"Çerez dosyası (*.txt)\0*.txt\0Tüm dosyalar\0*.*\0"); of.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&of)) {
                if (SessionImport(f)) { UseAppSession(); SetStatusText(TR(L"Oturum dosyası yüklendi.")); }
                else Msg(NULL, TR(L"Dosya kopyalanamadı."), MB_ICONWARNING);
            }
        }
        else if (c == 6) {
            if (!SessionForget()) { Msg(NULL, TR(L"Bazı öğeler silinemedi."), MB_ICONWARNING); return TRUE; }
            D_cookie = 0; SaveSettingInt(L"TarayiciOturumu", 0);
            SetStatusText(TR(L"Kayıtlı oturum dosyası silindi. (Giriş penceresinde siteden çıkış yaparak oradaki girişi de kapatabilirsin.)"));
        }
        else if (c >= 11 && c <= 14) { D_par = c - 10; SaveSettingInt(L"AyniAndaIndirme", D_par); StartNext(); }
        return TRUE;
    case ID_D_DIR: {
        m = CreatePopupMenu();
        wchar_t cur[MAX_PATH + 32], dd[MAX_PATH];
        wsprintfW(cur, TR(L"Şu an: %s"), DestDir(dd) ? dd : g_dirV);
        AppendMenuW(m, MF_STRING | MF_GRAYED, 9, cur);
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        AppendMenuW(m, MF_STRING | (D_dest[0] ? 0 : MF_CHECKED), 6, TR(L"İndirilenler klasörüne indir (listeye ekleme)"));
        HMENU pl = CreatePopupMenu();
        int npl = 0;
        {
            wchar_t pat[MAX_PATH]; PathJoin(pat, g_dirP, L"*");
            WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.' || npl >= 500) continue;
                    AppendMenuW(pl, MF_STRING | (!lstrcmpiW(fd.cFileName, D_dest) ? MF_CHECKED : 0), 100 + npl, fd.cFileName);
                    npl++;
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
        }
        if (npl) AppendMenuW(pl, MF_SEPARATOR, 0, NULL);
        AppendMenuW(pl, MF_STRING, 7, TR(L"+ Yeni oynatma listesi..."));
        AppendMenuW(m, MF_POPUP, (UINT_PTR)pl, TR(L"Doğrudan oynatma listesine indir"));
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
        AppendMenuW(m, MF_STRING, 1, TR(L"Klasörü aç"));
        AppendMenuW(m, MF_STRING, 2, TR(L"Başka bir klasör seç..."));
        AppendMenuW(m, MF_STRING, 3, TR(L"Varsayılana dön (Videolar\\VideoDownloader)"));
        RECT br; GetWindowRect(D_dir, &br);
        c = TrackPopupMenu(m, TPM_RETURNCMD, br.left, br.bottom + 2, 0, g_hwnd, NULL);
        wchar_t nm[MAX_PATH] = L"";
        if (c >= 100) GetMenuStringW(pl, c, nm, MAX_PATH, MF_BYCOMMAND);
        DestroyMenu(m);
        wchar_t d[MAX_PATH];
        if (c == 1) { const wchar_t *o = DestDir(d) ? d : g_dirV; SHCreateDirectoryExW(NULL, o, NULL); ShellExecuteW(g_hwnd, L"open", o, NULL, NULL, SW_SHOWNORMAL); }
        else if (c == 2 && ChooseFolder(NULL, TR(L"Tek videoların ve seslerin indirileceği klasörü seç:"), d)) { SetDest(NULL); SaveSetting(L"IndirmeKlasoru", d); ApplySettings(); UpdateLabels(); LibRefresh(); }
        else if (c == 3) { SetDest(NULL); SaveSetting(L"IndirmeKlasoru", L""); ApplySettings(); UpdateLabels(); LibRefresh(); }
        else if (c == 6) { SetDest(NULL); UpdateLabels(); SetStatusText(TR(L"İndirmeler İndirilenler klasörüne gidecek.")); }
        else if (c == 7) {
            if (AskName(NULL, TR(L"Oynatma listesinin adı (var olan bir adsa ona eklenir):"), TR(L"Yeni liste"), nm) && wcslen(g_dirP) + wcslen(nm) + 2 <= MAX_PATH) {
                PathJoin(d, g_dirP, nm); SHCreateDirectoryExW(NULL, d, NULL);
                if (DirExists(d)) { SetDest(nm); UpdateLabels(); LibRefresh(); }
            }
        }
        else if (c >= 100 && nm[0]) {
            SetDest(nm); UpdateLabels();
            wchar_t st[400]; _snwprintf(st, 399, TR(L"Yeni indirmeler doğrudan \"%.200s\" listesine gidecek."), nm); st[399] = 0; SetStatusText(st);
        }
        return TRUE;
    }
    }
    return FALSE;
}

// 0 otomatik (bu bilgisayar AV1 açabiliyorsa en küçük, yoksa uyumlu), 1 her yerde açılsın (H.264), 2 her zaman en küçük (AV1)
int DlCompat(void) { return D_uyum == 1 || (D_uyum == 0 && !SysCodec(1)); }

// ---------- kuyruk ----------
static void Repaint(void) { PostMessageW(g_hwnd, WM_APP_JOB, 0, 0); }
// yt-dlp şablonuna sabit metin eklerken yüzde işaretini çift yaz.
static void TemplateLiteral(wchar_t *out, const wchar_t *text, size_t limit) {
    for (size_t i = 0; i < limit && text[i]; i++) {
        if (text[i] == L'%') *out++ = L'%';
        *out++ = text[i];
    }
    *out = 0;
}
static BOOL BuildCmd(Job *j, wchar_t *cmd, size_t cap, const wchar_t *cf) {
    wchar_t fmt[400], extra[900] = L"", sortv[120] = L"", out[MAX_PATH * 2], newtsv[MAX_PATH], nm[40];
    wsprintfW(nm, L".vd\\yeni_%d.tsv", j->id); PathJoin(newtsv, g_root, nm);
    const wchar_t *outDir = j->dest[0] ? j->dest : j->playlist ? g_dirP : (j->audio ? g_dirA : g_dirV);
    if (j->caught && j->name[0]) {
        TemplateLiteral(out, j->name, 150);
        wcscat(out, L".%(ext)s");
    }
    else if (j->playlist && j->dest[0]) wcscpy(out, L"%(playlist_index)03d - %(title).100s.%(ext)s");
    else if (j->playlist) wcscpy(out, L"%(playlist_title|Oynatma listesi).60s\\%(playlist_index)03d - %(title).100s.%(ext)s");
    else wcscpy(out, L"%(title).120s.%(ext)s");   // uzun başlıklar Windows'un 260 karakterlik yol sınırını aşıp indirmeyi bozmasın
    // En küçük dosya: aynı çözünürlükte en verimli kodek (AV1 > VP9 > H.264) ve Opus ses seçilir.
    // Ses: MP3 VBR ~130 kbit/sn (kulakla farkı yok, 0 ayarına göre ~%45 daha küçük)
    if (j->audio) { lstrcpyW(fmt, L"ba/b"); lstrcpyW(extra, L"-x --audio-format mp3 --audio-quality 2 --embed-metadata --embed-thumbnail "); }
    else {
        int hq = QH[j->quality];
        // Sıralama önceliği: önce çözünürlük, sonra FPS (60 varsa 60), sonra en verimli kodek (aynı kalitede en küçük dosya)
        // ses: sitenin sunduğu en iyi ses (YouTube: ~130 kbit/sn Opus ya da 128 kbit/sn AAC). Eskiden 1080p ve altında ~70 kbit/sn seçiliyordu.
        // Uyumlu kip: Windows'un kendi oynatıcısı AV1/Opus açamıyorsa (veya kullanıcı "her yerde açılsın" dediyse)
        // H.264 + AAC seçilir; böylece dosya her bilgisayarda çift tıkla açılır.
        int cmp = DlCompat();
        const wchar_t *vc = cmp ? L"vcodec:avc1" : L"vcodec:av01";
        const wchar_t *ac = (cmp || !SysCodec(3)) ? L"acodec:aac" : L"acodec:opus";
        if (hq == 0) { lstrcpyW(fmt, L"bv*+ba/b"); wsprintfW(sortv, L"-S \"hdr:sdr,res,fps,%s,%s\" ", vc, ac); }
        else { wsprintfW(fmt, L"bv*[height<=%d]+ba/b[height<=%d]/b", hq, hq); wsprintfW(sortv, L"-S \"hdr:sdr,res:%d,fps,%s,%s\" ", hq, vc, ac); }
        lstrcpyW(extra, sortv); wcscat(extra, L"--merge-output-format mp4 --embed-metadata --embed-chapters ");
        if (j->sb) wcscat(extra, L"--sponsorblock-remove sponsor,selfpromo,interaction ");
        if (j->subs) {
            const wchar_t *lc = LangCode(LangCur()); wchar_t langs[64];
            if (j->subs == 1) wsprintfW(langs, L"%s.*,%s", lc, lc);
            else if (j->subs == 2) lstrcpyW(langs, L"en.*,en");
            else wsprintfW(langs, L"%s.*,%s,en.*,en", lc, lc);
            wchar_t s[200]; wsprintfW(s, L"--write-subs --write-auto-subs --sub-langs \"%s,-live_chat\" --sleep-subtitles 1 --embed-subs ", langs);
            wcscat(extra, s);
        }
    }
    // YouTube artık tüm biçimleri görmek için bir JavaScript motoru istiyor (yoksa yüksek çözünürlük/AV1 biçimleri eksik gelir)
    wchar_t js[MAX_PATH + 64] = L"", jp[MAX_PATH];
    if (DenoPath(jp)) wsprintfW(js, L"--js-runtimes \"deno:%s\" ", jp);
    else { PathJoin(jp, g_tools, L"qjs.exe"); if (FileExists(jp)) wsprintfW(js, L"--js-runtimes \"quickjs:%s\" ", jp); }
#ifdef VD_TEST
    { wchar_t *up = NULL; if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Downloads, 0, NULL, &up))) {
        PathJoin(jp, up, L"deno.exe"); if (FileExists(jp)) wsprintfW(js, L"--js-runtimes \"deno:%s\" ", jp);
        else { PathJoin(jp, up, L"qjs.exe"); if (FileExists(jp)) wsprintfW(js, L"--js-runtimes \"quickjs:%s\" ", jp); }
        CoTaskMemFree(up); } }
    { char a[600]; WideCharToMultiByte(CP_UTF8, 0, js, -1, a, 600, NULL, NULL); TestLog(a); }
#endif
    // korumalı siteler (Cloudflare vb.): tarayıcı gibi bağlan; giriş isteyen siteler: kullanıcının kendi tarayıcı oturumu
    wchar_t net[MAX_PATH + 1700] = L"";
    if (j->imp) wcscat(net, L"--impersonate chrome ");
    if (j->referer[0] && !wcschr(j->referer, L'"')) { wcscat(net, L"--referer \""); wcsncat(net, j->referer, 1000); wcscat(net, L"\" "); }
    if (j->ua[0] && !wcschr(j->ua, L'"')) { wcscat(net, L"--user-agent \""); wcsncat(net, j->ua, 290); wcscat(net, L"\" "); }
    if (j->ck == 1) { wchar_t t[MAX_PATH + 32]; wsprintfW(t, L"--cookies \"%s\" ", cf); wcscat(net, t); }   // program içi giriş penceresinin oturumu
    else if (j->ck) { static const wchar_t *BR[5] = { L"", L"", L"firefox", L"edge", L"chrome" }; wchar_t t[64]; wsprintfW(t, L"--cookies-from-browser %s ", BR[j->ck]); wcscat(net, t); }
    wcscat(net, L"-N 4 --retries 10 --fragment-retries 10 --extractor-retries 3 ");
    wchar_t pg[4096] = L"%(webpage_url)s", tsv[MAX_PATH * 2];
    if (j->caught && UrlOk(j->page)) TemplateLiteral(pg, j->page, ARRAYSIZE(j->page) - 1);
    TemplateLiteral(tsv, newtsv, MAX_PATH - 1);
    const wchar_t *progress = L"download:YUZDE|%(progress._percent_str)s|%(info.playlist_index)s|%(info.n_entries)s|%(progress._speed_str)s|%(progress._eta_str)s|%(info.title)s";   // başlık sonda: içinde | olabilir
    // -P bir klasör yoludur; listedeki % karakterleri çıktı şablonunun parçası olmaz.
    size_t len = wcslen(outDir);
    const wchar_t *tail = len && outDir[len - 1] == L'\\' ? L"\\" : L"";
    int n = _snwprintf(cmd, cap, L"\"%ls\\yt-dlp.exe\" -f \"%ls\" %ls%ls%ls--ffmpeg-location \"%ls\" "
        L"--ignore-config --ignore-errors --windows-filenames --no-colors --newline --encoding utf-8 --no-mtime "
        L"%ls -P \"%ls%ls\" -o \"%ls\" --progress-template \"%ls\" "
        L"--print-to-file \"after_move:%%(filepath)s\t%ls\t%%(uploader)s\" \"%ls\" -- \"%ls\"",
        g_tools, fmt, extra, net, js, g_tools, j->playlist ? L"--yes-playlist" : L"--no-playlist",
        outDir, tail, out, progress, pg, tsv, j->url);
    return n > 0 && (size_t)n < cap;
}
static void HandleLine(Job *j, char *line) {
#ifdef VD_TEST
    if (!strstr(line, "[download]") || strstr(line, "Destination") || strstr(line, "100%")) TestLog(line);
#endif
    wchar_t *l = FromUtf8(line);
    if (!l) return;
    if (wcsstr(l, L"WinError 4551") || wcsstr(l, L"Application Control policy")) j->sac = 1;   // Akıllı Uygulama Denetimi bir modülü engelledi
    if (!wcsncmp(l, L"YUZDE|", 6)) {
        wchar_t *p[6] = { 0 }; int k = 0;
        wchar_t *c = l + 6; p[k++] = c;
        while (*c && k < 6) { if (*c == L'|') { *c = 0; p[k++] = c + 1; } c++; }
        double pct = 0; { wchar_t *q = p[0]; while (*q && !(*q >= L'0' && *q <= L'9')) q++; pct = wcstod(q, NULL); }
        j->pct = (int)pct;
        if (k >= 6 && p[5][0] && wcscmp(p[5], L"NA")) lstrcpynW(j->title, p[5], MAX_PATH);
        wchar_t pos[32] = L"";
        if (k >= 3 && wcscmp(p[1], L"NA") && wcscmp(p[2], L"NA")) wsprintfW(pos, L"[%.6s/%.6s]  ·  ", p[1], p[2]);
        wchar_t *sp = k >= 4 ? p[3] : L"", *eta = k >= 5 ? p[4] : L"";
        while (*sp == L' ') sp++; while (*eta == L' ') eta++;
        wsprintfW(j->info, TR(L"%s%%%d  ·  %.24s  ·  kalan %.24s"), pos, j->pct, wcscmp(sp, L"NA") ? sp : L"-", wcscmp(eta, L"NA") ? eta : L"-");
        Repaint();
    } else if (wcsstr(l, L"[Merger]") || wcsstr(l, L"[ExtractAudio]") || wcsstr(l, L"[EmbedSubtitle]")) {
        lstrcpynW(j->info, wcsstr(l, L"ExtractAudio") ? TR(L"MP3'e dönüştürülüyor...") : TR(L"Görüntü ve ses birleştiriliyor..."), 256);
        Repaint();
    } else if (j->subs && (((!wcsncmp(l, L"WARNING", 7) || !wcsncmp(l, L"ERROR", 5)) &&
               (wcsstr(l, L"subtitles") || wcsstr(l, L"Subtitles"))) || !wcsncmp(l, L"[info] There are no subtitles", 29))) {
        // altyazı alınamadı: video yine de iner; bitince kullanıcıya sebebi söylenir
        wchar_t low[1024]; lstrcpynW(low, l, 1024); CharLowerW(low);
        j->subWarn = 1;
        if (wcsstr(low, L"429") || wcsstr(low, L"too many")) lstrcpynW(j->subErr, TR(L"site çok fazla istek olduğunu söyledi, biraz sonra tekrar dene"), 200);
        else if (wcsstr(low, L"no subtitles") || wcsstr(low, L"there are no") || wcsstr(low, L"not available")) lstrcpynW(j->subErr, TR(L"bu video için seçilen dilde altyazı yok"), 200);
        else if (!j->subErr[0]) lstrcpynW(j->subErr, TR(L"altyazı dosyası indirilemedi"), 200);
    } else if (!wcsncmp(l, L"ERROR", 5)) {
        const wchar_t *msg = l + 5;
        if (*msg == L':') msg++;
        while (*msg == L' ') msg++;
        if (!*msg) msg = l;
        wchar_t low[1024]; lstrcpynW(low, l, 1024); CharLowerW(low);
        if (wcsstr(low, L"http error 404") || wcsstr(low, L"http error 410")) msg = TR(L"Bu adreste video yok (sayfa bulunamadı). Bağlantıyı kontrol et.");
        else if (ConnectionError(low)) msg = TR(L"Bağlantı koptu. İnternetini kontrol et.");
        else if (j->ck) {   // tarayıcı oturumu denemesi sırasında gelen her hata: sıradaki tarayıcıya geç
            msg = TR(L"Bu video giriş gerektiriyor. Videoyu izlediğin tarayıcıda (en iyi Firefox) siteye giriş yap, tarayıcıyı kapat ve TEKRAR DENE'ye bas."); j->errKind = 2;
        } else if (wcsstr(low, L"unsupported url") || wcsstr(low, L"is not a valid url") || wcsstr(low, L"no video formats") || wcsstr(low, L"no video could be found")
                   || wcsstr(low, L"unable to extract") || wcsstr(low, L"no media found")) {
            msg = TR(L"Bu sayfada video otomatik bulunamadı. Satırdaki \"TEKRAR DENE\" ile videoyu program içi tarayıcıda oynatıp yakalayabilirsin."); j->errKind = 3;
        } else if (wcsstr(low, L"sign in") || wcsstr(low, L"login") || wcsstr(low, L"log in") || wcsstr(low, L"logged-in") || wcsstr(low, L"registered users")
                   || wcsstr(low, L"age-restricted") || wcsstr(low, L"confirm your age") || wcsstr(low, L"age verification") || wcsstr(low, L"age gate") || wcsstr(low, L"18+")
                   || wcsstr(low, L"private") || wcsstr(low, L"members only") || wcsstr(low, L"premium")
                   || wcsstr(low, L"use --cookies") || wcsstr(low, L"authentication") || wcsstr(low, L"http error 401")) {
            msg = TR(L"Bu video giriş gerektiriyor. Videoyu izlediğin tarayıcıda (en iyi Firefox) siteye giriş yap, tarayıcıyı kapat ve TEKRAR DENE'ye bas."); j->errKind = 2;
        } else if (wcsstr(low, L"http error 403") || wcsstr(low, L"cloudflare") || wcsstr(low, L"impersonat") || wcsstr(low, L"anti-bot") || wcsstr(low, L"http error 429")) {
            msg = TR(L"Site indirmeyi engelledi. Biraz sonra TEKRAR DENE'ye bas."); j->errKind = 1;
        } else if (wcsstr(low, L"not available in your country") || wcsstr(low, L"geo restrict")) msg = TR(L"Bu video bulunduğun ülkede yayınlanmıyor.");
        else if (wcsstr(low, L"unable to download")) msg = TR(L"Bağlantı koptu. İnternetini kontrol et.");
        else if (wcsstr(low, L"drm")) msg = TR(L"Bu video kopya korumalı (DRM). Yasal olarak indirilemez; ekran kaydı da korumalı görüntüyü siyah alır.");
        if (!j->err[0] || j->errKind) lstrcpynW(j->err, msg, 300);
    }
    free(l);
}
static BOOL DownloadSucceeded(BOOL exited, DWORD code, const wchar_t *error) {
    return exited && code == 0 && !error[0];
}

// The UI owns the Job until it consumes the worker's final message.
static SRWLOCK jobLock = SRWLOCK_INIT;
static void StopJob(Job *j, int reason) {
    AcquireSRWLockExclusive(&jobLock);
    j->stop = reason;
    if (j->job) TerminateJobObject(j->job, 1);
    ReleaseSRWLockExclusive(&jobLock);
}

static DWORD WINAPI JobThread(LPVOID p) {
    Job *j = (Job *)p;
    for (int i = 0; i < 600 && g_updating && !j->stop; i++) { lstrcpyW(j->info, TR(L"İndirici güncelleniyor...")); Repaint(); Sleep(100); }
    const size_t cap = 16384;   // sayfa adresi, başvuru adresi ve akış adresi birlikte sığmalı
    wchar_t *cmd = (wchar_t *)malloc(cap * sizeof(wchar_t));
  for (;;) {
    if (j->stop) { j->state = j->stop == 2 ? 5 : 2; break; }
    j->err[0] = 0; j->errKind = 0; j->sac = 0;
    wchar_t session[MAX_PATH] = L"";
    if (!cmd || (j->ck == 1 && !SessionTemp(session))) {
        j->state = 3;
        lstrcpynW(j->err, TR(L"Geçici dosya yazılamadı."), 300);
        break;
    }
    if (!BuildCmd(j, cmd, cap, session)) {
        if (*session) DeleteFileW(session);
        j->state = 3;
        lstrcpynW(j->err, TR(L"Bu ad çok uzun."), 300);
        break;
    }
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        if (*session) DeleteFileW(session);
        j->state = 3;
        lstrcpynW(j->err, TR(L"İndirici başlatılamadı. Antivirüs engelliyor olabilir."), 300);
        break;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = wr; si.hStdError = wr;
    PROCESS_INFORMATION pi;
    HANDLE job = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li; memset(&li, 0, sizeof(li));
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job || !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &li, sizeof(li)) ||
        !StartPiped(cmd, CREATE_NO_WINDOW | CREATE_SUSPENDED, g_tools, &si, &pi)) {
        DWORD le = GetLastError();
        if (*session) DeleteFileW(session);
        CloseHandle(rd); CloseHandle(wr); if (job) CloseHandle(job);
        lstrcpyW(j->err, SacEngel(le, 0) ? TR(L"Windows'un Akıllı Uygulama Denetimi indiriciyi engelledi.") : TR(L"İndirici başlatılamadı. Antivirüs engelliyor olabilir."));
        SacKontrol(le, 0);
        free(cmd); j->state = 3; PostMessageW(g_hwnd, WM_APP_JOB, 1, (LPARAM)j); return 0;
    }
    if (!AssignProcessToJobObject(job, pi.hProcess) || ResumeThread(pi.hThread) == (DWORD)-1) {
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        CloseHandle(rd); CloseHandle(wr); CloseHandle(job);
        if (*session) DeleteFileW(session);
        j->state = 3;
        lstrcpynW(j->err, TR(L"İndirici başlatılamadı. Antivirüs engelliyor olabilir."), 300);
        break;
    }
    AcquireSRWLockExclusive(&jobLock);
    j->job = job;
    ReleaseSRWLockExclusive(&jobLock);
    CloseHandle(pi.hThread); CloseHandle(wr);
    if (j->stop) TerminateJobObject(job, 1);
    char buf[4096], line[8192]; int ln = 0; DWORD got;
    while (ReadFile(rd, buf, sizeof(buf), &got, NULL) && got > 0) {
        for (DWORD i = 0; i < got; i++) {
            char c = buf[i];
            if (c == '\n' || c == '\r') { if (ln) { line[ln] = 0; HandleLine(j, line); ln = 0; } }
            else if (ln < (int)sizeof(line) - 1) line[ln++] = c;
        }
    }
    if (ln) { line[ln] = 0; HandleLine(j, line); }
    CloseHandle(rd);
    DWORD code = 1;
    BOOL exited = WaitForSingleObject(pi.hProcess, 5000) == WAIT_OBJECT_0
                  && GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION ai;
    for (int i = 0; i < 100; i++) { if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &ai, sizeof(ai), NULL) || !ai.ActiveProcesses) break; Sleep(100); }
    AcquireSRWLockExclusive(&jobLock);
    j->job = NULL;
    ReleaseSRWLockExclusive(&jobLock);
    CloseHandle(job);
    if (*session) DeleteFileW(session);
    if (j->stop) { j->state = (j->stop == 2) ? 5 : 2; break; }   // 2: duraklatıldı, 5: iptal
    if (exited && code != 0 && (SacEngel(0, code) || j->sac)) {   // Windows Akıllı Uygulama Denetimi yt-dlp'yi ya da bir modülünü engelledi
        SacKontrol(0, 0xC0E90002u);
        if (!j->err[0]) lstrcpyW(j->err, TR(L"Windows'un Akıllı Uygulama Denetimi indiriciyi engelledi."));
    } else if (exited && code >= 0xC0000000u && !j->err[0])   // Windows hata kodu (çökme)
        _snwprintf(j->err, 299, TR(L"İndirici beklenmedik şekilde kapandı (kod 0x%08X)."), (unsigned)code);
    if (DownloadSucceeded(exited, code, j->err)) { j->state = 4; break; }
    if (!j->err[0]) lstrcpynW(j->err, TR(L"Bir indirme tamamlanamadı. Satırdaki \"TEKRAR DENE\" ile yeniden deneyebilirsin."), 300);
    // otomatik ikinci deneme: korumalı site -> tarayıcı gibi bağlan; giriş gerekli -> tarayıcı oturumları sırayla
    if ((j->errKind == 1 || j->errKind == 3) && !j->imp) { j->imp = 1; lstrcpyW(j->info, TR(L"Site korumalı, tarayıcı gibi bağlanılıyor...")); Repaint(); continue; }
    if (j->errKind == 2 && j->ck < (D_cookie == 1 ? 4 : D_cookie == 2 ? 1 : 0)) {
        j->ck++; j->imp = 1;
        if (j->ck == 1) { wchar_t cf[MAX_PATH]; LoginPaths(NULL, cf); if (!FileExists(cf)) { if (D_cookie != 1) { j->state = 3; break; } j->ck = 2; } }
        static const wchar_t *NM[5] = { L"", L"program içi giriş", L"Firefox", L"Edge", L"Chrome" };
        _snwprintf(j->info, 255, TR(L"Giriş gerekiyor: %s oturumun deneniyor..."), TR(NM[j->ck])); Repaint(); continue; }
    j->state = 3; break;
  }
    free(cmd);
    PostMessageW(g_hwnd, WM_APP_JOB, 1, (LPARAM)j);
    return 0;
}
static void StartNext(void) {
    for (int i = 0; i < g_njobs && D_nact < D_par; i++) if (g_jobs[i]->state == 0) {
        Job *j = g_jobs[i];
        j->state = 1; j->stop = 0; j->err[0] = 0; j->info[0] = 0; j->running = 1; D_nact++;
        HANDLE worker = CreateThread(NULL, 0, JobThread, j, 0, NULL);
        if (worker) CloseHandle(worker);
        else {
            j->state = 3;
            lstrcpynW(j->err, TR(L"İndirici başlatılamadı. Antivirüs engelliyor olabilir."), 300);
            PostMessageW(g_hwnd, WM_APP_JOB, 1, (LPARAM)j);
        }
    }
}
// indirilen dosyaları küçültme kuyruğuna ekle (bilgi dosyası MetaImportNew'da silinmeden önce okunur)
static void QueueShrink(const wchar_t *tsv, Job *j) {
    if (!D_shrink || j->audio) return;
    HANDLE f = CreateFileW(tsv, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    static char buf[1 << 18]; DWORD rd = 0; ReadFile(f, buf, sizeof(buf) - 1, &rd, NULL); buf[rd] = 0; CloseHandle(f);
    char *line = buf;
    while (*line) {
        char *nl = strchr(line, '\n'); if (nl) *nl = 0;
        char *t = strchr(line, '\t'); if (t) *t = 0;
        size_t L = strlen(line); if (L && line[L - 1] == '\r') line[L - 1] = 0;
        if (*line) { wchar_t *w = FromUtf8(line); if (FileExists(w) && IsVideoExt(w)) ShrinkAdd(w, 1); free(w); }
        if (!nl) break;
        line = nl + 1;
    }
}
int DlActiveCount(void) { int n = 0; for (int i = 0; i < g_njobs; i++) if (g_jobs[i]->state <= 1 || g_jobs[i]->running) n++; return n; }   // bekleyen + inen (hatalı/duraklatılmış sayılmaz)
static void RemoveJob(Job *j) {
    for (int i = 0; i < g_njobs; i++) if (g_jobs[i] == j) { memmove(&g_jobs[i], &g_jobs[i + 1], sizeof(Job *) * (g_njobs - i - 1)); g_njobs--; break; }
    free(j);
    SaveJobs();
}
// Sitede video otomatik bulunamadıysa sayfa program içi tarayıcıda açılır; kullanıcı videoyu oynatınca
// sayfanın çektiği video akışı (m3u8/mpd/mp4) yakalanır ve aynı oturum, başvuru sayfası ve tarayıcı kimliğiyle indirilir.
static BOOL CatchJob(Job *j) {
    if (!g_ready) return FALSE;
    wchar_t *media = (wchar_t *)calloc(2048, sizeof(wchar_t)), title[MAX_PATH] = L"", ua[300] = L"", page[2048] = L"";
    if (!media) return FALSE;
    int r = CatchWindow(j->page[0] ? j->page : j->url, media, 2048, title, ua, page);
    BOOL ok = r > 0 && UrlOk(media);
    if (ok) {
        if (!j->page[0]) lstrcpynW(j->page, j->url, 2048);
        if (UrlOk(page)) lstrcpynW(j->page, page, 2048);
        lstrcpynW(j->url, media, 2048); lstrcpynW(j->referer, j->page, 1024); lstrcpynW(j->ua, ua, 300);
        lstrcpynW(j->name, title, MAX_PATH); SanitizeName(j->name);
        if (!j->name[0]) lstrcpyW(j->name, L"Video");
        lstrcpynW(j->title, j->name, MAX_PATH);
        j->caught = 1; j->playlist = 0; j->imp = 0; j->ck = r == 2;
        j->subWarn = 0; j->subErr[0] = 0;
        j->state = 0; j->err[0] = 0; j->errKind = 0; j->pct = 0; j->info[0] = 0;
        SaveJobs(); StartNext(); LibRefresh();
        SetStatusText(TR(L"Video yakalandı, indiriliyor."));
    }
    free(media);
    return ok;
}
void DlOnMessage(WPARAM w, LPARAM l) {
    if (w == 1) {
        Job *j = (Job *)l;
        if (!j->running) return;
        j->running = 0; D_nact--;
#ifdef VD_TEST
        if (j->state==3 && !j->errKind && j->err[0]) TestLog("DOWNLOAD failed");
#endif
        if (j->stop == 2) j->state = 5;
        wchar_t newtsv[MAX_PATH], nm[40]; wsprintfW(nm, L".vd\\yeni_%d.tsv", j->id); PathJoin(newtsv, g_root, nm);
        if (j->state == 4 || j->state == 3) QueueShrink(newtsv, j);
        int got = MetaImportNew(newtsv);
        if (j->state == 3 && got > 0 && j->playlist) {   // listenin bir kısmı indi: başarı say, uyar
            wchar_t st[500]; wsprintfW(st, TR(L"Liste indirildi, ancak bazı videolar indirilemedi (%.200s)."), j->err);
            SetStatusText(st); RemoveJob(j); StartNext(); LibRefresh(); return;
        }
        if (j->state == 4) {
            wchar_t st[700];
            if (j->subWarn) _snwprintf(st, 699, TR(L"İndirme tamamlandı, ama altyazı alınamadı (%.150s): %.200s"), j->subErr, j->title[0] ? j->title : j->url);
            else if (j->dest[0]) { const wchar_t *bs = wcsrchr(j->dest, L'\\'); _snwprintf(st, 699, TR(L"İndirme tamamlandı ve \"%.100s\" listesine eklendi: %.200s"), bs ? bs + 1 : j->dest, j->title[0] ? j->title : j->url); }
            else _snwprintf(st, 699, TR(L"İndirme tamamlandı: %.200s"), j->title[0] ? j->title : j->url);
            st[699] = 0;
            SetStatusText(st);
            RemoveJob(j);
        } else if (j->state == 5) { SetStatusText(TR(L"İndirme iptal edildi.")); RemoveJob(j); }
        else if (j->state == 3 && j->errKind == 2 && !D_loginAsk) {
            D_loginAsk = TRUE;
            int r = Msg(NULL, TR(L"Bu video giriş istiyor.\n\nSiteye program içinden giriş yapmak ister misin? Açılacak pencerede kendi hesabınla giriş yap, sonra \"Girişi tamamladım\"a bas; indirme kendiliğinden yeniden başlar.\n\n"
                            L"(Edge ve Chrome açıkken oturum bilgilerini kilitlediği için doğrudan okunamıyor. Bu pencere her tarayıcıdan bağımsız çalışır, girişin bir kez yapılması yeter.)"), MB_YESNO | MB_ICONQUESTION);
            if (r == IDYES && LoginWindow(j->url) > 0) {
                UseAppSession();
                for (int i = 0; i < g_njobs; i++) if (g_jobs[i] == j) { j->ck = 0; j->imp = 0; DlResume(i); break; }
                SetStatusText(TR(L"Giriş kaydedildi. İndirme yeniden deneniyor."));
            } else SetStatusText(TR(L"Bir indirme tamamlanamadı. Satırdaki \"TEKRAR DENE\" ile yeniden deneyebilirsin."));
            D_loginAsk = FALSE;
        }
        else if (j->state == 3 && j->errKind == 3 && !j->caught && !D_loginAsk) {
            D_loginAsk = TRUE;
            int r = Msg(NULL, TR(L"Bu sitede video otomatik bulunamadı.\n\nSayfayı program içi tarayıcıda açmak ister misin? Açılan pencerede videoyu oynat (gerekirse yaş doğrulamasını onayla ya da giriş yap). "
                            L"Program sayfanın oynattığı videoyu yakalar; \"Bulunan videoyu indir\"e basınca indirme başlar."), MB_YESNO | MB_ICONQUESTION);
            if (r != IDYES || !CatchJob(j)) SetStatusText(TR(L"Bir indirme tamamlanamadı. Satırdaki \"TEKRAR DENE\" ile yeniden deneyebilirsin."));
            D_loginAsk = FALSE;
        }
        else if (j->state == 3) SetStatusText(TR(L"Bir indirme tamamlanamadı. Satırdaki \"TEKRAR DENE\" ile yeniden deneyebilirsin."));
        StartNext();
        LibRefresh();
    } else LibInvalidate();   // sadece ilerleme: listeyi yeniden çiz
}
#ifdef VD_TEST
void DlTestAdd(int scope, int fmt, int q, const wchar_t *url) {
    int a = D_scopeV, b = D_fmtV, c = D_qV, d = D_subV;
    D_scopeV = scope; D_fmtV = fmt; D_qV = q; D_subV = 0;
    DlAddUrl(url);
    D_scopeV = a; D_fmtV = b; D_qV = c; D_subV = d;
}
#endif
#ifdef VD_TEST
void DlTestDest(const wchar_t *name) { wchar_t d[MAX_PATH]; SetDest(name); if (DestDir(d)) SHCreateDirectoryExW(NULL, d, NULL); UpdateLabels(); }
#endif
static void AddUrlTo(const wchar_t *url, const wchar_t *dir) {
    if (!UrlOk(url)) { Msg(NULL, TR(L"Bu bir video bağlantısı değil.\n\nTarayıcıda videonun adres çubuğundaki bağlantıyı (https:// ile başlayan) kopyala."), MB_ICONINFORMATION); return; }
    if (g_njobs >= 64) { Msg(NULL, TR(L"Kuyrukta çok fazla indirme var. Biraz bekle."), MB_ICONINFORMATION); return; }
    BOOL yt = IsYouTube(url);   // liste denetimi yalnızca YouTube bağlantılarında; diğer sitelerde kararı indirici verir
    int list=yt ? YouTubeList(url) : 0;
    if (D_scopeV == 1 && yt && !list) {
        Msg(NULL, TR(L"Bu bağlantı bir oynatma listesi değil.\n\nTek video indirmek için \"Tür\" menüsünden \"Tek video\"yu seç."), MB_ICONINFORMATION);
        return;
    }
    if (D_scopeV == 0 && list==2) {
        Msg(NULL, TR(L"Bu bir oynatma listesi bağlantısı.\n\nListenin tamamını indirmek için \"Tür\" menüsünden \"Oynatma listesi\"ni seç."), MB_ICONINFORMATION);
        return;
    }
    Job *j = (Job *)calloc(1, sizeof(Job));
    if (!j) { SetStatusText(TR(L"Kuyrukta çok fazla indirme var. Biraz bekle.")); return; }
    lstrcpynW(j->url, url, 2048);
    j->audio = D_fmtV; j->playlist = D_scopeV; j->quality = D_qV; j->subs = D_fmtV ? 0 : D_subV;
    j->id = D_nextId++; j->sb = D_sb && yt && !D_fmtV;
    if (dir) lstrcpynW(j->dest, dir, MAX_PATH);
    else { DlCheckDestination(); DestDir(j->dest); }
    g_jobs[g_njobs++] = j;
    SHCreateDirectoryExW(NULL, g_dirV, NULL); SHCreateDirectoryExW(NULL, g_dirA, NULL); SHCreateDirectoryExW(NULL, g_dirP, NULL);
    SetStatusText(TR(L"İndirme kuyruğa eklendi."));
    SaveJobs(); StartNext();
    LibRefresh();
}
void DlAddUrl(const wchar_t *url) { AddUrlTo(url, NULL); }
void DlPasteAndGo(void) { DlPasteTo(NULL); }
static wchar_t *FirstWebLink(wchar_t *text) {
    for (wchar_t *p=text;*p;p++) {
        if (*p!=L'h' && *p!=L'H') continue;
        if (!_wcsnicmp(p,L"https://",8) || !_wcsnicmp(p,L"http://",7)) return p;
    }
    return text;
}
void DlPasteTo(const wchar_t *dir) {
    if (!g_ready) { Msg(NULL, TR(L"Program hâlâ hazırlanıyor, birkaç saniye bekle."), MB_ICONINFORMATION); return; }
    wchar_t url[2048] = L"";
    if (OpenClipboard(g_hwnd)) {
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        if (h) { wchar_t *t = (wchar_t *)GlobalLock(h); if (t) { lstrcpynW(url, t, 2048); GlobalUnlock(h); } }
        CloseClipboard();
    }
    wchar_t *s = url; while (*s && wcschr(L" \t\r\n\"<", *s)) s++;
    size_t n = wcslen(s); while (n && wcschr(L" \t\r\n\">", s[n - 1])) s[--n] = 0;
    // panodaki metnin içinde bir bağlantı varsa onu al (ör. "şuna bak: https://...")
    s=FirstWebLink(s);
    wchar_t fixed[2048];
    if (!_wcsnicmp(s, L"www.", 4) || !_wcsnicmp(s, L"youtu.be/", 9) || !_wcsnicmp(s, L"m.", 2)) { swprintf(fixed, ARRAYSIZE(fixed), L"https://%.2000ls", s); s = fixed; }
    if (_wcsnicmp(s, L"http://", 7) && _wcsnicmp(s, L"https://", 8)) {
        Msg(NULL, TR(L"Panoda bir video bağlantısı yok.\n\nTarayıcıda videonun adres çubuğundaki bağlantıyı kopyala (Ctrl+C), sonra \"Bağlantıyı Yapıştır\"a bas."), MB_ICONINFORMATION);
        return;
    }
    for (wchar_t *c = s; *c; c++) if (*c == L'"' || *c == L' ' || *c == L'\r' || *c == L'\n' || *c == L'\t' || *c == L'>') { *c = 0; break; }
    AddUrlTo(s, dir);
}
void DlPause(int i) {
    if (i < 0 || i >= g_njobs) return;
    Job *j = g_jobs[i];
    if (j->state == 1) StopJob(j, 1);
    else if (j->state == 0) { j->state = 2; Repaint(); }
}
void DlResume(int i) {
    if (i < 0 || i >= g_njobs) return;
    Job *j = g_jobs[i];
    if (!j->running && j->state == 3 && j->errKind == 3 && !j->caught) { CatchJob(j); return; }
    if (!j->running && (j->state == 2 || j->state == 3)) {
        j->state = 0; j->imp = 0; j->err[0] = 0; j->subWarn = 0; j->subErr[0] = 0;
        if (!j->caught) j->ck = 0;
        StartNext(); LibRefresh();
    }
}
void DlCancel(int i) {
    if (i < 0 || i >= g_njobs) return;
    Job *j = g_jobs[i];
    if (j->running) StopJob(j, 2);
    else { RemoveJob(j); LibRefresh(); }
}
void DlStopAll(void) {
    SaveJobs();
    for (int i = 0; i < g_njobs; i++) if (g_jobs[i]->running) StopJob(g_jobs[i], 2);
}
