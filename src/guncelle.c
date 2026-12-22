// VideoDownloader - program içi güncelleme
// Yayın yeri: GitHub deposundaki guncelleme/ klasörü. Orada "surum.txt" (sürüm bilgisi), "app.exe" (yalnız program, ~2 MB) ve
// gerekirse "VideoDownloader.exe" (tam paket) durur.
// Güncellemeyi doğrulandığı haliyle sakla. Araçlar ayrı paket olarak yönetilir.
//
// surum.txt biçimi (UTF-8, satır satır):
//   surum 5.9.9
//   app <bayt> <sha256>
//   paket <araç paketi baytı>
//   tam <bayt> <sha256>
//   not <kısa açıklama>   (isteğe bağlı: not-en <English>, not-de <Deutsch> ...)
#include "common.h"
#include <wininet.h>
#include <wincrypt.h>
#include <shobjidl.h>

// Yayın yeri (sonu / ile biter). Boşsa güncelleme kapalıdır.
#ifndef UPD_BASE
#define UPD_BASE L"https://raw.githubusercontent.com/patronkomut/VideoDownloader/main/guncelleme/"
#endif
// main dalının son sürüm numarası (commit). GitHub'ın dosya sunucusu aynı adresi 5 dakikaya kadar önbellekten verir ve
// surum.txt ile app.exe ayrı ayrı bayatlar: yayından hemen sonra "program güncel" ya da "dosya bozuk" denirdi.
// Commit numaralı adresteki dosyalar hiç değişmez, bu yüzden ikisi her zaman birbirini tutar.
#ifndef UPD_HEAD
#define UPD_HEAD L"https://api.github.com/repos/patronkomut/VideoDownloader/commits/main"
#endif
#define UPD_RAW L"https://raw.githubusercontent.com/patronkomut/VideoDownloader/"
#define UPD_FIRST_MS 15000          // açılıştan sonraki ilk denetim
#define UPD_EVERY_MIN 180           // program açık kaldıkça denetim aralığı
#define UPD_RECENT_MIN 30           // yeniden açılışta bu kadar yakın zamanda denetlendiyse bekle
#define UPD_RETRY_MIN 10            // internet yoksa yeniden dene
static wchar_t U_base[600] = UPD_BASE;
static volatile LONG U_busy = 0;
static BOOL U_waiting = FALSE;      // yeni sürüm indi, kayıt/indirme/dışa aktarma bitsin diye bekliyor
static BOOL U_agreed = FALSE;       // bu denetimde kullanıcı "evet" dedi (önceki oturumdan kalan onay değil)
static wchar_t U_newVer[32], U_note[400], U_ready[MAX_PATH], U_err[300];
static long long U_progDone = -1, U_progTotal = 0;   // ilk açılışta araç paketi indirilirken durum çubuğunda ilerleme
static long long U_appTotal = 0;                      // yeni sürüm indirilirken toplam boy

static const char U_MAGIC[8] = { 'Y', 'T', 'H', 'Z', 'P', 'A', 'Y', 'L' };

static int VerNum(const wchar_t *v) { int a = 0, b = 0, c = 0; swscanf(v, L"%d.%d.%d", &a, &b, &c); return a * 10000 + b * 100 + c; }
int UpdVersion(void) { return VerNum(APP_VERSION); }
BOOL UpdAvailable(void) { return U_base[0] != 0; }

#ifdef VD_TEST
void UpdTestBase(const wchar_t *b) { lstrcpynW(U_base, b, 600); }
#endif

// Dosyayı yayın yerinden indir (en fazla maxSize bayt). Test derlemesinde yayın yeri yerel bir klasör olabilir.
static BOOL UGet(const wchar_t *base, const wchar_t *name, const wchar_t *dst, long long maxSize, int tries, const wchar_t *header) {
    wchar_t url[800]; _snwprintf(url, 799, L"%ls%ls", base, name); url[799] = 0;
#ifdef VD_TEST
    if (url[1] == L':') return CopyFileW(url, dst, FALSE);
#endif
    if (_wcsnicmp(url, L"https://", 8)) return FALSE;
    const DWORD cap = 1 << 16; BYTE *buf = (BYTE *)malloc(cap);   // aynı anda iki indirme olabilir: ortak tampon kullanma
    HINTERNET net = buf ? InternetOpenW(L"VideoDownloader/" APP_VERSION, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0) : NULL;
    if (!net) { free(buf); return FALSE; }
    DWORD wait = 30000; InternetSetOptionW(net, INTERNET_OPTION_CONNECT_TIMEOUT, &wait, sizeof(wait)); InternetSetOptionW(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &wait, sizeof(wait));
    BOOL ok = FALSE;
    for (int att = 0; att < tries && !ok; att++) {
        if (att) Sleep(5000);
        HINTERNET u = InternetOpenUrlW(net, url, header, header ? (DWORD)-1 : 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE | INTERNET_FLAG_NO_COOKIES, 0);
        if (!u) continue;
        DWORD st = 0, sl = sizeof(st); HttpQueryInfoW(u, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &st, &sl, NULL);
        if (st != 200) { InternetCloseHandle(u); if (st == 404) break; continue; }
        HANDLE f = CreateFileW(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) { InternetCloseHandle(u); break; }
        DWORD got; long long tot = 0; BOOL bad = FALSE; int shown = -1;
        for (;;) {
            if (!InternetReadFile(u, buf, cap, &got)) { bad = TRUE; break; }
            if (!got) break;
            tot += got; if (tot > maxSize) { bad = TRUE; break; }
            if (U_progDone >= 0 && U_progTotal > 0 && ((tot - got) >> 20) != (tot >> 20)) {
                wchar_t t[512]; long long d = U_progDone + tot;
                wsprintfW(t, TR(L"İlk açılış: program araçları indiriliyor... %%%d  (%d / %d MB). Bu yalnızca bir kez yapılır."), (int)(d * 100 / U_progTotal), (int)(d >> 20), (int)(U_progTotal >> 20));
                SetStatusText(t);
            } else if (U_progDone < 0 && U_appTotal > 0 && (int)(tot * 100 / U_appTotal) != shown) {
                shown = (int)(tot * 100 / U_appTotal);
                wchar_t t[256]; wsprintfW(t, TR(L"VideoDownloader %s indiriliyor... %%%d"), U_newVer, shown);
                SetStatusText(t);
            }
            DWORD w; if (!WriteFile(f, buf, got, &w, NULL) || w != got) { bad = TRUE; break; }
        }
        CloseHandle(f); InternetCloseHandle(u);
        if (bad || tot == 0) DeleteFileW(dst); else ok = TRUE;
    }
    InternetCloseHandle(net); free(buf);
    return ok;
}
static BOOL UFetch(const wchar_t *name, const wchar_t *dst, long long maxSize) { return UGet(U_base, name, dst, maxSize, 3, NULL); }
// Dosyaların bulunduğu sabit adresi bul. Ulaşılamazsa (ağ engeli, istek sınırı) main dalının adresi kullanılır.
static void UpdFindBase(wchar_t *base, int cap) {
    lstrcpynW(base, U_base, cap);
    if (lstrcmpW(U_base, UPD_BASE)) return;   // deneme klasörü
    wchar_t tmp[MAX_PATH], f[MAX_PATH]; GetTempPathW(MAX_PATH, tmp); PathJoin(f, tmp, L"vd_surum_no.txt");
    if (!UGet(UPD_HEAD, L"", f, 4096, 1, L"Accept: application/vnd.github.sha\r\n")) return;
    char *t = ReadTextFile(f, 4096); DeleteFileW(f);
    if (t && strspn(t, "0123456789abcdef") == 40 && (!t[40] || t[40] == '\n' || t[40] == '\r')) {
        t[40] = 0; _snwprintf(base, cap - 1, L"%ls%hs/guncelleme/", UPD_RAW, t); base[cap - 1] = 0;
    }
    free(t);
}

static long long FSize64(const wchar_t *p) { WIN32_FILE_ATTRIBUTE_DATA fa; if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) return -1; return ((long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow; }

// SHA-256 (küçük harf onaltılık)
BOOL Sha256File(const wchar_t *p, char out[65]) {
    HCRYPTPROV prov = 0; HCRYPTHASH h = 0; BOOL ok = FALSE; out[0] = 0;
    HANDLE f = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 10; i++) {   // yeni inen dosyayı antivirüs birkaç saniye tutabilir
        f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (f != INVALID_HANDLE_VALUE || (GetLastError() != ERROR_SHARING_VIOLATION && GetLastError() != ERROR_ACCESS_DENIED)) break;
        Sleep(500);
    }
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    if (CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) && CryptCreateHash(prov, CALG_SHA_256, 0, 0, &h)) {
        BYTE buf[65536]; DWORD rd; ok = TRUE;
        for (;;) {
            if (!ReadFile(f, buf, sizeof(buf), &rd, NULL)) { ok = FALSE; break; }
            if (!rd) break;
            if (!CryptHashData(h, buf, rd, 0)) { ok = FALSE; break; }
        }
        BYTE d[32]; DWORD dl = 32;
        if (ok && CryptGetHashParam(h, HP_HASHVAL, d, &dl, 0) && dl == 32) { for (int i = 0; i < 32; i++) sprintf(out + i * 2, "%02x", d[i]); }
        else ok = FALSE;
    }
    if (h) CryptDestroyHash(h); if (prov) CryptReleaseContext(prov, 0);
    CloseHandle(f);
    return ok;
}

// Bu exe'nin içindeki araç paketinin yeri ve boyu
BOOL UpdOwnPayload(const wchar_t *self, long long *off, long long *len) {
    HANDLE f = CreateFileW(self, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER sz, pos; if (!GetFileSizeEx(f, &sz)) { CloseHandle(f); return FALSE; } pos.QuadPart = sz.QuadPart - 16;
    unsigned char tr[16]; DWORD rd = 0; BOOL ok = FALSE;
    if (sz.QuadPart > 16 && SetFilePointerEx(f, pos, NULL, FILE_BEGIN) && ReadFile(f, tr, 16, &rd, NULL) && rd == 16 && !memcmp(tr + 8, U_MAGIC, 8)) {
        unsigned long long o; memcpy(&o, tr, 8);
        if ((long long)o > 0 && (long long)o < sz.QuadPart - 16) { *off = (long long)o; *len = sz.QuadPart - 16 - (long long)o; ok = TRUE; }
    }
    CloseHandle(f);
    return ok;
}

static BOOL LooksLikeExe(const wchar_t *p) {
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (f == INVALID_HANDLE_VALUE) return FALSE;
    char mz[2] = { 0 }; DWORD rd = 0; ReadFile(f, mz, 2, &rd, NULL); CloseHandle(f); return rd == 2 && mz[0] == 'M' && mz[1] == 'Z';
}

static BOOL UpdCanPrompt(void) {
    return !g_updating && !RecBusy() && !DlActiveCount() && !EdBusy() &&
           IsWindowVisible(g_hwnd) && !IsIconic(g_hwnd) && IsWindowEnabled(g_hwnd);
}

int UpdConsent(BOOL manual) {
    if (!manual && (!GetSettingInt(L"OtoGuncelle", 1) || !UpdCanPrompt())) return UPD_DEFER;
    wchar_t question[900];
    _snwprintf(question, 899, TR(L"VideoDownloader %ls çıktı. Sende kurulu olan: %ls.\n\n%ls%lsŞimdi indirilip yeni sürüme geçilsin mi?\n(Program kendiliğinden kapanıp yeni sürümle açılır. Açık oynatıcı da kapanır.)"),
               U_newVer, APP_VERSION, U_note, U_note[0] ? L"\n\n" : L"");
    question[899] = 0;
    return Msg(NULL, question, MB_YESNO | (manual ? 0 : MB_DEFBUTTON2) | MB_ICONQUESTION) == IDYES ? UPD_YES : UPD_NO;
}

// Hatada kısa süre sonra yeniden dene; diğer sonuçlarda olağan aralığı bekle (dakika)
static int UpdNextMinutes(int result) {
    return result == 2 ? UPD_RETRY_MIN : UPD_EVERY_MIN;
}
static int UpdNow(void) {   // dakika (1601'den beri)
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    return (int)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 600000000ULL);
}

static int UpdDay(void) {
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    return (int)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 864000000000ULL);
}

static DWORD WINAPI UpdThread(LPVOID a) {
    BOOL manual = (BOOL)(INT_PTR)a;
    VdBackgroundThread(BELOW_NORMAL_PRIORITY_CLASS);
    U_err[0] = 0; U_newVer[0] = 0; U_note[0] = 0; U_ready[0] = 0;
    U_agreed = FALSE;
    int result = 0;   // 0 güncel, 1 hazır, 2 hata, 3 reddedildi, 4 ertelendi
    wchar_t tmp[MAX_PATH], man[MAX_PATH], self[MAX_PATH], dir[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp); PathJoin(man, tmp, L"vd_surum.txt");
    GetModuleFileNameW(NULL, self, MAX_PATH); lstrcpynW(dir, self, MAX_PATH); { wchar_t *b = wcsrchr(dir, L'\\'); if (b) *b = 0; }
    wchar_t base[600]; UpdFindBase(base, 600);
    if (!UGet(base, L"surum.txt", man, 64 * 1024, 3, NULL)) { lstrcpyW(U_err, TR(L"Güncelleme bilgisine ulaşılamadı (internet bağlantısını kontrol et).")); result = 2; goto done; }
    {
        char *txt = ReadTextFile(man, 64 * 1024);
        DeleteFileW(man);
        if (!txt) { result = 2; goto done; }
        char ver[32] = "", appSha[80] = "", note[600] = "", noteL[600] = "", noteEn[600] = ""; long long appSize = 0;
        for (char *q = txt; *q; ) {
            char *e = strchr(q, '\n'); if (e) *e = 0;
            size_t n = strlen(q); if (n && q[n - 1] == '\r') q[n - 1] = 0;
            if (!strncmp(q, "surum ", 6)) lstrcpynA(ver, q + 6, 32);
            else if (!strncmp(q, "app ", 4)) sscanf(q + 4, "%lld %64s", &appSize, appSha);
            else if (!strncmp(q, "not ", 4)) lstrcpynA(note, q + 4, 600);
            else if (!strncmp(q, "not-", 4)) {   // "not-de ..." gibi dile özel açıklama; yoksa Türkçe dışındaki dillerde "not-en"
                const char *sp = strchr(q + 4, ' ');
                if (sp && sp - (q + 4) < 8) {
                    char code[8] = "", cur[8] = ""; memcpy(code, q + 4, sp - (q + 4)); code[sp - (q + 4)] = 0;
                    WideCharToMultiByte(CP_UTF8, 0, LangCode(LangCur()), -1, cur, 8, NULL, NULL);
                    if (!_stricmp(code, cur)) lstrcpynA(noteL, sp + 1, 600);
                    else if (!_stricmp(code, "en")) lstrcpynA(noteEn, sp + 1, 600);
                }
            }
            if (!e) break; q = e + 1;
        }
        free(txt);
        if (noteL[0]) lstrcpynA(note, noteL, 600);
        else if (!LangIsTr() && noteEn[0]) lstrcpynA(note, noteEn, 600);
        MultiByteToWideChar(CP_UTF8, 0, ver, -1, U_newVer, 32);
        MultiByteToWideChar(CP_UTF8, 0, note, -1, U_note, 400);
        U_note[399] = 0;   // 400 karakterden uzun not dönüştürülemez: sonu kesilsin, sonlandırıcısız kalmasın
        for (wchar_t *c = U_newVer; *c; c++) if (!((*c >= L'0' && *c <= L'9') || *c == L'.')) { *c = 0; break; }
        if (!U_newVer[0] || VerNum(U_newVer) <= VerNum(APP_VERSION)) { result = 0; goto done; }
        if (appSize <= 0 || appSize >= (32LL << 20) || strlen(appSha) != 64 ||
            strspn(appSha, "0123456789abcdefABCDEF") != 64) { result = 2; goto done; }
        int ver1 = VerNum(U_newVer);
        if (!manual && GetSettingInt(L"GuncellemeHayir", 0) == ver1 && GetSettingInt(L"GuncellemeHayirGunu", 0) == UpdDay()) { result = 3; goto done; }   // bugün "hayır" dendi
        // İndirme bitmeden program kapatıldıysa onay saklıdır: yeniden sormadan indir
        if (GetSettingInt(L"GuncellemeOnay", 0) != ver1) {
            LRESULT decision = SendMessageW(g_hwnd, WM_UPD_CONSENT, manual, 0);
            if (decision != UPD_YES) {
                if (decision == UPD_NO) { SaveSettingInt(L"GuncellemeHayir", ver1); SaveSettingInt(L"GuncellemeHayirGunu", UpdDay()); }
                result = decision == UPD_DEFER ? 4 : 3; goto done;
            }
            U_agreed = TRUE;
            SaveSettingInt(L"GuncellemeOnay", ver1);
        }
        wchar_t nm[64], dst[MAX_PATH], part[MAX_PATH + 16];
        _snwprintf(nm, 63, L"VideoDownloader %ls.exe", U_newVer); nm[63] = 0;
        if (wcslen(dir) + wcslen(nm) + 14 >= MAX_PATH) { result = 2; goto done; }
        PathJoin(dst, dir, nm); wsprintfW(part, L"%s.indiriliyor", dst);
        char sh[65];
        U_appTotal = appSize;
        BOOL got = UGet(base, L"app.exe", part, appSize, 3, NULL);
        U_appTotal = 0;
        if (!got || FSize64(part) != appSize ||
            !Sha256File(part, sh) || _stricmp(sh, appSha) || !LooksLikeExe(part)) {
            DeleteFileW(part);
            lstrcpyW(U_err, TR(L"Yeni sürüm indirilemedi ya da dosya bozuk geldi. Sonra tekrar denenecek."));
            result = 2; goto done;
        }
        BOOL moved = FALSE;
        for (int i = 0; i < 10 && !moved; i++) { if (i) Sleep(500); moved = MoveFileExW(part, dst, MOVEFILE_REPLACE_EXISTING); }
        if (!moved) { DeleteFileW(part); lstrcpyW(U_err, TR(L"Yeni sürüm diske yazılamadı.")); result = 2; goto done; }
        lstrcpynW(U_ready, dst, MAX_PATH);
        wchar_t digest[65];
        MultiByteToWideChar(CP_UTF8, 0, sh, -1, digest, 65);
        SaveSetting(L"GuncellemeOnceki", self);
        SaveSetting(L"GuncellemeSHA256", digest);
        SaveSetting(L"GuncellemeHazir", dst); SaveSettingInt(L"GuncellemeSurum", VerNum(U_newVer)); SaveSettingInt(L"GuncellemeDeneme", 0);
        SaveSetting(L"GuncellemeOnay", NULL);
        result = 1;
    }
done:
    if (result != 2 && result != 4) SaveSettingInt(L"GuncellemeDenetim", UpdNow());
#ifdef VD_TEST
    { char b[600], *u1 = ToUtf8(U_newVer), *u2 = ToUtf8(U_err), *u3 = ToUtf8(U_ready); snprintf(b, sizeof b, "UPD sonuc=%d surum=%s hata=%s hazir=%s", result, u1, u2, u3); TestLog(b); free(u1); free(u2); free(u3); }
#endif
    if (!PostMessageW(g_hwnd, WM_APP_UPD, (WPARAM)result, (LPARAM)manual))
        InterlockedExchange(&U_busy, 0);
    return 0;
}

// Açılıştan ne kadar sonra denetlensin (milisaniye). Az önce denetlendiyse kalan süreyi bekle.
static UINT UpdFirstDelay(int now, int last, BOOL agreed) {
    int age = now - last;
    if (agreed || age < 0 || age >= UPD_RECENT_MIN) return UPD_FIRST_MS;
    return (UINT)(UPD_RECENT_MIN - age) * 60000;
}
void UpdSchedule(void) {
    if (U_waiting) return;
    KillTimer(g_hwnd, TIMER_UPDATE);
    if (!U_base[0] || !GetSettingInt(L"OtoGuncelle", 1)) return;
    SetTimer(g_hwnd, TIMER_UPDATE, UpdFirstDelay(UpdNow(), GetSettingInt(L"GuncellemeDenetim", 0), GetSettingInt(L"GuncellemeOnay", 0) > VerNum(APP_VERSION)), NULL);
}
static void UpdOffer(void);

void UpdCheck(BOOL manual) {
    if (U_waiting && !U_busy) {   // yeni sürüm zaten indi: yeniden indirme, geçmeyi öner
        if (manual || (UpdCanPrompt() && !PlayerInFront())) UpdOffer();
        return;
    }
    KillTimer(g_hwnd, TIMER_UPDATE);
    if (!U_base[0]) { if (manual) Msg(NULL, TR(L"Güncelleme yeri henüz ayarlanmadı."), MB_ICONINFORMATION); return; }
    if (!manual) {
        if (!GetSettingInt(L"OtoGuncelle", 1)) return;
        if (!UpdCanPrompt() || PlayerInFront()) { SetTimer(g_hwnd, TIMER_UPDATE, 5000, NULL); return; }
    }
    if (InterlockedExchange(&U_busy, 1)) { if (manual) SetStatusText(TR(L"Güncelleme zaten denetleniyor...")); return; }
    if (manual) SetStatusText(TR(L"Güncelleme denetleniyor..."));
    HANDLE t = CreateThread(NULL, 0, UpdThread, (LPVOID)(INT_PTR)manual, 0, NULL); if (t) CloseHandle(t); else InterlockedExchange(&U_busy, 0);
}

// İndirme ile daha sonraki başlatma arasında silinen veya değişen dosyaları reddet.
static BOOL PendingIntact(const wchar_t *path) {
    wchar_t expected[66], actual[65];
    char hash[65];
    if (GetPrivateProfileStringW(L"Ayarlar", L"GuncellemeSHA256", L"", expected, 66, g_ini) == 64 &&
        Sha256File(path, hash) && MultiByteToWideChar(CP_UTF8, 0, hash, -1, actual, 65) &&
        !_wcsicmp(expected, actual)) return TRUE;
    SaveSetting(L"GuncellemeHazir", NULL);
    Msg(NULL, TR(L"Yeni sürüm indirilemedi ya da dosya bozuk geldi. Sonra tekrar denenecek."), MB_ICONWARNING);
    return FALSE;
}

static BOOL UpdateBlocked(DWORD error) {
    if (!SacEngel(error, 0) && error != ERROR_VIRUS_INFECTED &&
        error != ERROR_VIRUS_DELETED && error != ERROR_ACCESS_DISABLED_BY_POLICY) return FALSE;
    SaveSetting(L"GuncellemeHazir", NULL);
    SacGoster();
    return TRUE;
}

// Yeni sürümü başlat, bu programı kapat
static void UpdRestart(const wchar_t *exe) {
    if (!PendingIntact(exe)) return;
    wchar_t self[MAX_PATH], cmd[MAX_PATH * 2 + 40]; GetModuleFileNameW(NULL, self, MAX_PATH);
    _snwprintf(cmd, MAX_PATH * 2 + 39, L"\"%ls\" --guncellendi \"%ls\"", exe, self); cmd[MAX_PATH * 2 + 39] = 0;
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        if (UpdateBlocked(GetLastError())) return;
        Msg(NULL, TR(L"Yeni sürüm başlatılamadı. Program bir dahaki açılışta tekrar dener."), MB_ICONWARNING); return; }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    U_waiting = FALSE; KillTimer(g_hwnd, TIMER_UPDATE);
    PlayerClose();   // oynatıcı ayrı süreç: açık kalırsa yeni programda videolar eski sürümün oynatıcısında açılırdı
    PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
}
#ifdef VD_TEST
void UpdTestRestart(void) { if (U_ready[0]) UpdRestart(U_ready); }
#endif

// Yeni sürüm indi ama hemen geçilemedi: iş bitince bir kez sor
static void UpdOffer(void) {
    KillTimer(g_hwnd, TIMER_UPDATE); U_waiting = FALSE;
    wchar_t t[700];
    _snwprintf(t, 699, TR(L"VideoDownloader'ın yeni sürümü hazır: %ls\n\n%ls%lsŞimdi yeniden başlatılıp yeni sürüme geçilsin mi?\n(Hayır dersen bir dahaki açılışta geçilir.)"),
               U_newVer, U_note, U_note[0] ? L"\n\n" : L""); t[699] = 0;
    if (Msg(NULL, t, MB_YESNO | MB_DEFBUTTON2 | MB_ICONINFORMATION) != IDYES) return;
    if (g_updating || RecBusy() || DlActiveCount() > 0 || EdBusy()) { Msg(NULL, TR(L"Önce kaydı, indirmeleri ya da dışa aktarmayı bitir; sonra programı kapatıp açman yeterli."), MB_ICONINFORMATION); return; }
    UpdRestart(U_ready);
}

static void ShowUpdateResult(WPARAM w, LPARAM l) {
    int result = (int)w; BOOL manual = (BOOL)l;
    if (GetSettingInt(L"OtoGuncelle", 1)) SetTimer(g_hwnd, TIMER_UPDATE, result == 4 ? 5000 : (UINT)UpdNextMinutes(result) * 60000, NULL);
    if (result == 4) return;
    if (result == 3) { if (manual) SetStatusText(APP_NAME); return; }
    if (result == 0) { if (manual) { wchar_t t[256]; wsprintfW(t, TR(L"Program güncel (sürüm %s)."), APP_VERSION); SetStatusText(t); Msg(NULL, t, MB_ICONINFORMATION); } return; }
    if (result == 2) { if (!manual && U_agreed) SetStatusText(U_err); if (manual) Msg(NULL, U_err[0] ? U_err : TR(L"Güncelleme denetlenemedi."), MB_ICONWARNING); return; }
#ifdef VD_TEST
    SetStatusText(L"Test: güncelleme hazır (UPDRESTART ile geçilir)."); return;
#endif
    // Kullanıcı az önce onayladı: boştaysak ikinci kez sormadan geç
    if (U_agreed && UpdCanPrompt()) { UpdRestart(U_ready); return; }
    wchar_t t[256];
    _snwprintf(t, 255, TR(L"VideoDownloader %ls indirildi. İşin bitince geçmek için sorulacak."), U_newVer); t[255] = 0;
    SetStatusText(t);
    U_waiting = TRUE; SetTimer(g_hwnd, TIMER_UPDATE, 5000, NULL);
}

void UpdOnMsg(WPARAM w, LPARAM l) {
    ShowUpdateResult(w, l);
    InterlockedExchange(&U_busy, 0);
}

// ---------- açılışta çağrılır (WinMain) ----------
// 1) "--guncellendi <eski>" ile açıldıysak eski sürümün kapanmasını bekle (tek kopya kilidi serbest kalsın)
void UpdWaitOld(const wchar_t *mutexName) {
    for (int i = 0; i < 150; i++) {   // en fazla 30 sn
        HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, mutexName);
        if (!m) return;
        CloseHandle(m); Sleep(200);
    }
}
// 2) Daha önce indirilmiş ama geçilmemiş yeni sürüm varsa ona geç. TRUE dönerse bu süreç hemen kapanmalı.
BOOL UpdSwitchPending(void) {
    wchar_t p[MAX_PATH] = L"", self[MAX_PATH];
    GetPrivateProfileStringW(L"Ayarlar", L"GuncellemeHazir", L"", p, MAX_PATH, g_ini);
    if (!p[0]) return FALSE;
    GetModuleFileNameW(NULL, self, MAX_PATH);
    int tries = GetSettingInt(L"GuncellemeDeneme", 0);
    if (!lstrcmpiW(p, self) || !FileExists(p) || GetSettingInt(L"GuncellemeSurum", 0) <= VerNum(APP_VERSION) || tries >= 2) {
        SaveSetting(L"GuncellemeHazir", NULL); return FALSE;
    }
    if (!PendingIntact(p)) return FALSE;
    SaveSettingInt(L"GuncellemeDeneme", tries + 1);   // yeni sürüm açılamıyorsa sonsuza dek denemesin
    wchar_t cmd[MAX_PATH * 2 + 40]; _snwprintf(cmd, MAX_PATH * 2 + 39, L"\"%ls\" --guncellendi \"%ls\"", p, self); cmd[MAX_PATH * 2 + 39] = 0;
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi;
    if (!CreateProcessW(p, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        UpdateBlocked(GetLastError());
        return FALSE;
    }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return TRUE;
}
// Klasörde tam olarak eski exe'yi gösteren kısayolları yeni sürüme çevir. Başka hiçbir kısayola dokunulmaz.
static void UpdRetargetIn(const wchar_t *desk, const wchar_t *old, const wchar_t *self) {
    wchar_t pat[MAX_PATH], lnk[MAX_PATH], cur[MAX_PATH], icon[MAX_PATH];
    size_t dl = wcslen(desk);
    WIN32_FIND_DATAW fd; HANDLE h = INVALID_HANDLE_VALUE;
    if (dl + 8 < MAX_PATH) { PathJoin(pat, desk, L"*.lnk"); h = FindFirstFileW(pat, &fd); }
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || dl + wcslen(fd.cFileName) + 2 >= MAX_PATH) continue;
            PathJoin(lnk, desk, fd.cFileName);
            IShellLinkW *sl = NULL; IPersistFile *pf = NULL;
            if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl))) break;
            if (SUCCEEDED(sl->lpVtbl->QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
                cur[0] = 0;
                if (SUCCEEDED(pf->lpVtbl->Load(pf, lnk, STGM_READ)) && sl->lpVtbl->GetPath(sl, cur, MAX_PATH, NULL, 0) == S_OK &&
                    !lstrcmpiW(cur, old)) {
                    int idx = 0; icon[0] = 0;
                    if (SUCCEEDED(sl->lpVtbl->GetIconLocation(sl, icon, MAX_PATH, &idx)) && !lstrcmpiW(icon, old))
                        sl->lpVtbl->SetIconLocation(sl, self, idx);
                    if (SUCCEEDED(sl->lpVtbl->SetPath(sl, self))) pf->lpVtbl->Save(pf, lnk, TRUE);
                }
                pf->lpVtbl->Release(pf);
            }
            sl->lpVtbl->Release(sl);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}
// Masaüstü ve görev çubuğu: yoksa kullanıcının kendi simgesi eski sürümü açmayı sürdürür ya da bozulurdu
static void UpdRetargetShortcuts(const wchar_t *old, const wchar_t *self) {
    HRESULT ci = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    wchar_t *dir = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Desktop, 0, NULL, &dir))) { UpdRetargetIn(dir, old, self); CoTaskMemFree(dir); }
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_RoamingAppData, 0, NULL, &dir))) {
        wchar_t pins[MAX_PATH];
        if (wcslen(dir) + 72 < MAX_PATH) { PathJoin(pins, dir, L"Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar"); UpdRetargetIn(pins, old, self); }
        CoTaskMemFree(dir);
    }
    if (SUCCEEDED(ci)) CoUninitialize();
}
// 3) Yeni sürüm sorunsuz açıldı: eski exe'yi Geri Dönüşüm Kutusu'na gönder, bekleyen güncelleme kaydını temizle
static DWORD WINAPI UpdCleanupThread(LPVOID a) {
    wchar_t *old = (wchar_t *)a; Sleep(3000);
    wchar_t self[MAX_PATH]; GetModuleFileNameW(NULL, self, MAX_PATH);
    const wchar_t *nm = wcsrchr(old, L'\\'); nm = nm ? nm + 1 : old;
    size_t n = wcslen(nm);
    // yalnız bir VideoDownloader exe'si ve bu exe'nin kendisi değilse
    if (lstrcmpiW(old, self) && !_wcsnicmp(nm, L"VideoDownloader", 15) && n > 4 && !lstrcmpiW(nm + n - 4, L".exe")) {
        UpdRetargetShortcuts(old, self);   // eski dosya silinemese bile simgeler yeni sürümü açsın
        for (int i = 0; i < 10 && FileExists(old); i++) {
            wchar_t from[MAX_PATH + 2]; memset(from, 0, sizeof(from)); lstrcpynW(from, old, MAX_PATH);
            SHFILEOPSTRUCTW op; memset(&op, 0, sizeof(op));
            op.wFunc = FO_DELETE; op.pFrom = from; op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
            if (SHFileOperationW(&op) == 0 && !FileExists(old)) break;
            Sleep(2000);   // eski sürümün oynatıcısı hâlâ açık olabilir
        }
    }
    if (!FileExists(old)) SaveSetting(L"GuncellemeSil", NULL);   // silinemediyse kayıt kalır, bir dahaki açılışta yeniden denenir
    free(old);
    return 0;
}
static void UpdCleanup(const wchar_t *old) {
    wchar_t *copy = _wcsdup(old);
    if (!copy) return;
    HANDLE th = CreateThread(NULL, 0, UpdCleanupThread, copy, 0, NULL);
    if (th) CloseHandle(th); else free(copy);
}
void UpdAfterStart(const wchar_t *oldExe) {
    wchar_t p[MAX_PATH] = L"", self[MAX_PATH]; GetModuleFileNameW(NULL, self, MAX_PATH);
    GetPrivateProfileStringW(L"Ayarlar", L"GuncellemeHazir", L"", p, MAX_PATH, g_ini);
    if (!p[0] || lstrcmpiW(p, self)) {   // önceki güncellemede silinemeyen eski exe
        GetPrivateProfileStringW(L"Ayarlar", L"GuncellemeSil", L"", p, MAX_PATH, g_ini);
        if (p[0] && (!oldExe || !oldExe[0])) UpdCleanup(p);
        return;
    }
    wchar_t previous[MAX_PATH] = L"";
    GetPrivateProfileStringW(L"Ayarlar", L"GuncellemeOnceki", L"", previous, MAX_PATH, g_ini);
    SaveSetting(L"GuncellemeHazir", NULL);
    SaveSetting(L"GuncellemeOnceki", NULL);
    SaveSettingInt(L"GuncellemeDeneme", 0);
    if (oldExe && oldExe[0]) {
        wchar_t t[300]; wsprintfW(t, TR(L"VideoDownloader %s sürümüne güncellendi."), APP_VERSION); SetStatusText(t);
        const wchar_t *leaf = wcsrchr(self, L'\\');
        const wchar_t *oldLeaf = wcsrchr(oldExe, L'\\');
        // 6.2.3 ve öncesi GuncellemeOnceki yazmıyordu; onların verdiği "--guncellendi" yolu bizi indiren exe'nin
        // kendisi. Kayıt hiç yoksa ona güven: yoksa eski exe yerinde kalıyor, kullanıcı hep eski sürümü açıyordu.
        if (!leaf || !oldLeaf || (previous[0] && lstrcmpiW(previous, oldExe)) || leaf-self != oldLeaf-oldExe ||
            _wcsnicmp(self, oldExe, (size_t)(leaf-self))) return;
        SaveSetting(L"GuncellemeSil", oldExe);
        UpdCleanup(oldExe);
    }
}

// ---------- ilk açılış: araç paketi exe'nin içinde yoksa GitHub'dan indir ----------
// guncelleme/paket.txt: "boyut <bayt>", "sha <sha256>", "parca <dosya> <bayt> <sha256>" (GitHub'ın 100 MB dosya sınırı yüzünden parçalı)
BOOL UpdFetchPayload(const wchar_t *zipOut, wchar_t *err, int errCap) {
    err[0] = 0;
    if (!U_base[0]) { lstrcpynW(err, TR(L"İndirme yeri ayarlı değil."), errCap); return FALSE; }
    wchar_t tmp[MAX_PATH], man[MAX_PATH], prt[MAX_PATH]; GetTempPathW(MAX_PATH, tmp);
    PathJoin(man, tmp, L"vd_paket.txt"); PathJoin(prt, tmp, L"vd_paket_parca.bin");
    SetStatusText(TR(L"İlk açılış: program araçları indiriliyor..."));
    if (!UFetch(L"paket.txt", man, 64 * 1024)) { lstrcpynW(err, TR(L"Program araçları indirilemedi. İnternet bağlantını kontrol edip programı yeniden aç."), errCap); return FALSE; }
    char *txt = ReadTextFile(man, 64 * 1024);
    DeleteFileW(man);
    if (!txt) { lstrcpynW(err, TR(L"Paket bilgisi hatalı."), errCap); return FALSE; }
    long long total = 0; char allSha[80] = "";
    char names[16][64], shas[16][80]; long long sizes[16]; int np = 0;
    for (char *q = txt; *q; ) {
        char *e = strchr(q, '\n'); if (e) *e = 0;
        size_t n = strlen(q); if (n && q[n - 1] == '\r') q[n - 1] = 0;
        if (!strncmp(q, "boyut ", 6)) total = _atoi64(q + 6);
        else if (!strncmp(q, "sha ", 4)) sscanf(q + 4, "%64s", allSha);
        else if (!strncmp(q, "parca ", 6) && np < 16) { if (sscanf(q + 6, "%63s %lld %64s", names[np], &sizes[np], shas[np]) == 3) np++; }
        if (!e) break; q = e + 1;
    }
    free(txt);
    long long sum = 0; for (int i = 0; i < np; i++) {
        if (sizes[i] <= 0 || sizes[i] > (2LL << 30) || strlen(shas[i]) != 64) {
            lstrcpynW(err, TR(L"Paket bilgisi hatalı."), errCap); return FALSE;
        }
        sum += sizes[i]; for (char *c = names[i]; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_')) { lstrcpynW(err, TR(L"Paket bilgisi hatalı."), errCap); return FALSE; } }
    if (!np || total <= 0 || sum != total || total > (2LL << 30)) { lstrcpynW(err, TR(L"Paket bilgisi hatalı."), errCap); return FALSE; }
    HANDLE o = CreateFileW(zipOut, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (o == INVALID_HANDLE_VALUE) { lstrcpynW(err, TR(L"Geçici klasöre yazılamadı."), errCap); return FALSE; }
    BOOL ok = TRUE; U_progTotal = total; U_progDone = 0;
    static BYTE buf[1 << 20];
    for (int i = 0; i < np && ok; i++) {
        wchar_t wn[64]; MultiByteToWideChar(CP_UTF8, 0, names[i], -1, wn, 64);
        char sh[65];
        if (!UFetch(wn, prt, sizes[i]) || FSize64(prt) != sizes[i] || !Sha256File(prt, sh) || _stricmp(sh, shas[i])) { ok = FALSE; break; }
        HANDLE pf = CreateFileW(prt, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (pf == INVALID_HANDLE_VALUE) { ok = FALSE; break; }
        DWORD r2, w2; while (ReadFile(pf, buf, sizeof(buf), &r2, NULL) && r2) { if (!WriteFile(o, buf, r2, &w2, NULL) || w2 != r2) { ok = FALSE; break; } }
        CloseHandle(pf); DeleteFileW(prt);
        U_progDone += sizes[i];
    }
    if (!CloseHandle(o)) ok = FALSE;
    U_progDone = -1;
    if (ok) { char sh[65]; ok = FSize64(zipOut) == total && Sha256File(zipOut, sh) && !_stricmp(sh, allSha); }
    if (!ok) { DeleteFileW(zipOut); lstrcpynW(err, TR(L"Program araçları indirilemedi ya da bozuk geldi. İnternet bağlantını kontrol edip programı yeniden aç."), errCap); }
    else SetStatusText(TR(L"İlk açılış: program araçları açılıyor..."));
    return ok;
}
