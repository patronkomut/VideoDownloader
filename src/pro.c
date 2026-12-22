// Profesyonel editör: Shotcut (ücretsiz, açık kaynak, GPL; https://shotcut.org) ayrı bir program olarak bağlanır.
// Programın içine gömülmez: ilk kullanımda resmi GitHub sürümünden indirilip
// %LOCALAPPDATA%\VideoDownloader\shotcut altına açılır ve oradan çalıştırılır.
// Bizim editördeki proje MLT (Shotcut'un proje biçimi) olarak yazılıp Shotcut'ta açılabilir (editor.c: EdOpenInPro).
#include "common.h"
#include "resume.h"
#include <shlobj.h>

static volatile LONG P_busy = 0;
static wchar_t P_pending[MAX_PATH * 2];
static wchar_t P_err[300];
static BOOL P_open, P_engine;   // indirme bitince: Shotcut'ı aç / motoru editör önizlemesine bağla
void EdEngineReady(void);

static void ProDir(wchar_t *out) {
    wchar_t *la = NULL; out[0] = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) { PathJoin(out, la, L"VideoDownloader\\shotcut"); CoTaskMemFree(la); }
}
// dir altında (en fazla 2 seviye) shotcut.exe ara
static BOOL FindExe(const wchar_t *dir, wchar_t *out, int depth) {
    wchar_t p[MAX_PATH]; PathJoin(p, dir, L"shotcut.exe");
    if (FileExists(p)) { lstrcpyW(out, p); return TRUE; }
    if (depth <= 0) return FALSE;
    wchar_t pat[MAX_PATH]; PathJoin(pat, dir, L"*");
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    BOOL ok = FALSE;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') {
            wchar_t sub[MAX_PATH]; PathJoin(sub, dir, fd.cFileName);
            if (FindExe(sub, out, depth - 1)) { ok = TRUE; break; }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}
BOOL ProInstalled(wchar_t *exe) { wchar_t d[MAX_PATH], tmp[MAX_PATH]; ProDir(d); return d[0] && FindExe(d, exe ? exe : tmp, 2); }

static void Launch(const wchar_t *exe, const wchar_t *file) {
    wchar_t args[MAX_PATH * 2 + 8] = L"";
    if (file && file[0]) wsprintfW(args, L"\"%s\"", file);
    ShellExecuteW(g_hwnd, L"open", exe, args[0] ? args : NULL, NULL, SW_SHOWNORMAL);
}

// ---------- indirme (arka plan) ----------
static char *HttpGetSmall(HINTERNET net, const wchar_t *url, DWORD max) {
    HINTERNET u = InternetOpenUrlW(net, url, L"Accept: application/vnd.github+json\r\n", (DWORD)-1, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
    if (!u) return NULL;
    char *b = (char *)malloc(max + 1); DWORD n = 0, got;
    while (b && n < max && InternetReadFile(u, b + n, max - n, &got) && got) n += got;
    InternetCloseHandle(u);
    if (b) b[n] = 0;
    return b;
}
static DWORD WINAPI ProThread(LPVOID a) {
    (void)a;
    P_err[0] = 0;
    wchar_t dir[MAX_PATH]; ProDir(dir); SHCreateDirectoryExW(NULL, dir, NULL);
    HINTERNET net = InternetOpenW(L"VideoDownloader", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!net) { lstrcpyW(P_err, TR(L"İnternete bağlanılamadı.")); goto done; }
    // en son sürümün Windows 64 bit zip dosyası
    char *js = HttpGetSmall(net, L"https://api.github.com/repos/mltframework/shotcut/releases/latest", 1 << 20);
    char url[600] = ""; long long size = 0;   // size: toplam dosya boyutu (Content-Length / Range'den)
    if (js) {
        for (char *p = js; (p = strstr(p, "\"browser_download_url\"")); p++) {
            char *q = strchr(p + 22, '"'); if (!q) break; q++;
            char *e = strchr(q, '"'); if (!e || e - q >= (int)sizeof(url)) continue;
            char tmp[600]; memcpy(tmp, q, e - q); tmp[e - q] = 0;
            const char *nm = strrchr(tmp, '/'); nm = nm ? nm + 1 : tmp;
            if (!strncmp(nm, "shotcut-win64-", 14) && strlen(nm) >= 4 && !strcmp(nm + strlen(nm) - 4, ".zip")) { lstrcpyA(url, tmp); break; }
        }
        free(js);
    }
    if (!url[0]) { lstrcpyW(P_err, TR(L"Shotcut'un indirme bağlantısı bulunamadı (GitHub'a ulaşılamadı).")); InternetCloseHandle(net); goto done; }
    wchar_t wurl[600]; MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 600);
    const wchar_t *asset = wcsrchr(wurl, L'/');
    if (!asset || !asset[1] || wcspbrk(asset + 1, L"\\:?#") || wcslen(dir) + wcslen(asset) >= MAX_PATH) {
        InternetCloseHandle(net); lstrcpyW(P_err, TR(L"Dosya yazılamadı.")); goto done;
    }
    // Do not append a newer release to an older, interrupted ZIP.
    wchar_t zip[MAX_PATH]; PathJoin(zip, dir, asset + 1);
    // Yavaş/kopan bağlantılara dayanıklı indirme: kopunca kaldığı yerden (HTTP Range) devam eder,
    // yarım dosya saklanır; program kapansa bile bir dahaki sefere devam edilir.
    { DWORD to = 60000; InternetSetOptionW(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &to, sizeof(to)); InternetSetOptionW(net, INTERNET_OPTION_CONNECT_TIMEOUT, &to, sizeof(to)); }
    HANDLE f = CreateFileW(zip, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { InternetCloseHandle(net); lstrcpyW(P_err, TR(L"Dosya yazılamadı.")); goto done; }
    LARGE_INTEGER zero = {0}, position = {0};
    BOOL positioned = SetFilePointerEx(f, zero, &position, FILE_END);
    long long tot = position.QuadPart;
    static BYTE buf[1 << 16]; DWORD got; int lastPct = -1; BOOL ok = FALSE;
    for (int attempt = 0; attempt < 40 && positioned && !ok; attempt++) {
        wchar_t hdr[80] = L""; if (tot > 0) swprintf(hdr, 80, L"Range: bytes=%lld-\r\n", tot);
        HINTERNET u = InternetOpenUrlW(net, wurl, hdr[0] ? hdr : NULL, (DWORD)wcslen(hdr), INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
        if (!u) { Sleep(3000); continue; }
        long long end = 0;
        int partStatus = PreparePart(u, f, &tot, &size, &end);
        if (partStatus != PART_READ) {
            InternetCloseHandle(u);
            if (partStatus == PART_FAIL) break;
            Sleep(3000);
            continue;
        }
        BOOL broke = FALSE;
        for (;;) {
            if (!InternetReadFile(u, buf, sizeof(buf), &got)) { broke = TRUE; break; }
            if (!got) break;
            if (end && got > end - tot) { broke = TRUE; break; }
            DWORD wr; if (!WriteFile(f, buf, got, &wr, NULL) || wr != got) { broke = TRUE; attempt = 99; break; }
            tot += got;
            int pct = size > 0 ? (int)(tot * 100 / size) : 0;
            if (pct != lastPct) { lastPct = pct; PostMessageW(g_hwnd, WM_APP_PRO, 1, size > 0 ? pct : -(int)(tot >> 20)); }
        }
        InternetCloseHandle(u);
        if (!broke && (!size || tot == size)) ok = TRUE;
        else Sleep(2000);
    }
    if (ok && !FlushFileBuffers(f)) ok = FALSE;
    if (!CloseHandle(f)) ok = FALSE;
    InternetCloseHandle(net);
    if (!ok || tot < (10 << 20)) { lstrcpyW(P_err, TR(L"Shotcut indirmesi tamamlanamadı (bağlantı çok kez koptu). Tekrar denediğinde kaldığı yerden devam eder.")); goto done; }
    // aç: Windows 10/11'in kendi tar.exe'si zip açabilir
    PostMessageW(g_hwnd, WM_APP_PRO, 2, 0);
    {
        wchar_t sys[MAX_PATH], cmd[MAX_PATH * 3 + 64]; GetSystemDirectoryW(sys, MAX_PATH);
        wsprintfW(cmd, L"\"%s\\tar.exe\" -xf \"%s\" -C \"%s\"", sys, zip, dir);
        STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi;
        BOOL started = CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, NULL, dir, &si, &pi);
        if (started) { WaitForSingleObject(pi.hProcess, 10 * 60 * 1000); CloseHandle(pi.hProcess); CloseHandle(pi.hThread); }
        wchar_t exe[MAX_PATH];
        if (!started || !FindExe(dir, exe, 2)) {
            ShellUnzip(zip, dir);   // yedek: Windows Gezgini zip desteği (PowerShell yok)
        }
        DeleteFileW(zip);
        if (!FindExe(dir, exe, 2)) lstrcpyW(P_err, TR(L"Shotcut indirildi ama açılamadı."));
    }
done:
    PostMessageW(g_hwnd, WM_APP_PRO, 0, 0);
    return 0;
}

void ProOnMsg(WPARAM w, LPARAM l) {
    wchar_t t[400];
    if (w == 1) {
        if ((int)l >= 0) wsprintfW(t, TR(L"Profesyonel editör (Shotcut) indiriliyor... %%%d   –  yalnızca ilk seferde"), (int)l);
        else wsprintfW(t, TR(L"Profesyonel editör (Shotcut) indiriliyor... %d MB"), -(int)l);
        SetStatusText(t); return;
    }
    if (w == 2) { SetStatusText(TR(L"Profesyonel editör kuruluyor (dosyalar açılıyor)...")); return; }
    InterlockedExchange(&P_busy, 0);
    BOOL engine = P_engine, open = P_open;
    P_engine = P_open = FALSE;
    wchar_t exe[MAX_PATH];
    if (P_err[0] || !ProInstalled(exe)) { SetStatusText(TR(L"Profesyonel editör hazırlanamadı.")); Msg(NULL, P_err[0] ? P_err : TR(L"Profesyonel editör hazırlanamadı."), MB_ICONWARNING); return; }
    if (engine) { SetStatusText(TR(L"Profesyonel video motoru hazır.")); EdEngineReady(); }
    if (!open) return;
    SetStatusText(TR(L"Profesyonel editör hazır. Açılıyor..."));
    Launch(exe, P_pending);
}

// file: açılacak video ya da .mlt proje dosyası (boş olabilir)
void ProOpen(const wchar_t *file) {
    wchar_t exe[MAX_PATH];
    lstrcpynW(P_pending, file ? file : L"", MAX_PATH * 2);
    if (ProInstalled(exe)) { Launch(exe, P_pending); SetStatusText(TR(L"Profesyonel editör (Shotcut) açılıyor...")); return; }
    if (P_busy) { P_open = TRUE; SetStatusText(TR(L"Profesyonel editör hâlâ indiriliyor, bitince kendiliğinden açılacak.")); return; }
    if (Msg(NULL, TR(L"Profesyonel editör için ücretsiz ve açık kaynaklı Shotcut kullanılır.\n\n"
                  L"Çoklu iz, anahtar kare, yeşil ekran, otomatik altyazı ve yüzlerce efekt içerir.\n"
                  L"İlk kullanımda bir kez indirilir (yaklaşık 190 MB) ve bu bilgisayarda saklanır.\n\n"
                  L"Şimdi indirilsin mi?"), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    P_open = TRUE; P_engine = FALSE;
    InterlockedExchange(&P_busy, 1);
    HANDLE h = CreateThread(NULL, 0, ProThread, NULL, 0, NULL);
    if (h) CloseHandle(h); else { InterlockedExchange(&P_busy, 0); SetStatusText(TR(L"Profesyonel editör hazırlanamadı.")); return; }
    SetStatusText(TR(L"Profesyonel editör (Shotcut) indiriliyor..."));
}

// editör: profesyonel motoru (çoklu iz, yüzlerce efekt, Shotcut ile aynı görüntü) indir
void ProInstallEngine(void) {
    if (ProInstalled(NULL)) { EdEngineReady(); return; }
    if (P_busy) { P_engine = TRUE; SetStatusText(TR(L"Profesyonel motor hâlâ indiriliyor...")); return; }
    if (Msg(NULL, TR(L"Editör, Shotcut'ın profesyonel video motoruyla (MLT) çalışabilir:\n"
                  L"önizleme dışa aktarılan videoyla birebir aynı olur, yeşil ekran önizlemede de saydam görünür,\n"
                  L"çoklu iz ve gelişmiş efektler kullanılabilir.\n\n"
                  L"Motor ilk kullanımda bir kez indirilir (yaklaşık 190 MB). Şimdi indirilsin mi?"), MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    P_engine = TRUE; P_open = FALSE; P_pending[0] = 0;
    InterlockedExchange(&P_busy, 1);
    HANDLE h = CreateThread(NULL, 0, ProThread, NULL, 0, NULL);
    if (h) CloseHandle(h); else { InterlockedExchange(&P_busy, 0); SetStatusText(TR(L"Profesyonel editör hazırlanamadı.")); return; }
    SetStatusText(TR(L"Profesyonel video motoru indiriliyor..."));
}
