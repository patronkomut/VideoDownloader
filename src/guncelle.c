// VideoDownloader - program içi güncelleme
// Yayın yeri: GitHub deposundaki guncelleme/ klasörü. Orada "surum.txt" (sürüm bilgisi), "app.exe" (yalnız program, ~2 MB) ve
// gerekirse "VideoDownloader.exe" (tam paket) durur.
// Araç paketi (ffmpeg, yt-dlp, mpv... ~147 MB) değişmediyse yalnızca 2 MB'lık program indirilir ve bilgisayardaki
// paketle birleştirilir; değiştiyse tam dosya indirilir. Yeni sürüm eskisinin yanına "VideoDownloader X.exe" olarak yazılır,
// program yeniden başlayınca eskisi Geri Dönüşüm Kutusu'na gider.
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

// Yayın yeri (sonu / ile biter). Boşsa güncelleme kapalıdır.
#ifndef UPD_BASE
#define UPD_BASE L"https://raw.githubusercontent.com/patronkomut/VideoDownloader/main/guncelleme/"
#endif
static wchar_t U_base[600] = UPD_BASE;
static volatile LONG U_busy = 0;
static wchar_t U_newVer[32], U_note[400], U_ready[MAX_PATH], U_err[300];
static long long U_progDone = -1, U_progTotal = 0;   // ilk açılışta araç paketi indirilirken durum çubuğunda ilerleme
static int U_manual = 0;   // kullanıcı "şimdi denetle" dedi: sonucu her durumda göster
static const char U_MAGIC[8] = { 'Y', 'T', 'H', 'Z', 'P', 'A', 'Y', 'L' };

static int VerNum(const wchar_t *v) { int a = 0, b = 0, c = 0; swscanf(v, L"%d.%d.%d", &a, &b, &c); return a * 10000 + b * 100 + c; }
BOOL UpdAvailable(void) { return U_base[0] != 0; }

#ifdef VD_TEST
void UpdTestBase(const wchar_t *b) { lstrcpynW(U_base, b, 600); }
#endif

// Dosyayı yayın yerinden indir (en fazla maxSize bayt). Test derlemesinde yayın yeri yerel bir klasör olabilir.
static BOOL UFetch(const wchar_t *name, const wchar_t *dst, long long maxSize) {
    wchar_t url[800]; _snwprintf(url, 799, L"%ls%ls", U_base, name); url[799] = 0;
#ifdef VD_TEST
    if (url[1] == L':') return CopyFileW(url, dst, FALSE);
#endif
    if (_wcsnicmp(url, L"https://", 8)) return FALSE;
    HINTERNET net = InternetOpenW(L"VideoDownloader/" APP_VERSION, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!net) return FALSE;
    BOOL ok = FALSE;
    for (int att = 0; att < 3 && !ok; att++) {
        if (att) Sleep(5000);
        HINTERNET u = InternetOpenUrlW(net, url, NULL, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE | INTERNET_FLAG_NO_COOKIES, 0);
        if (!u) continue;
        DWORD st = 0, sl = sizeof(st); HttpQueryInfoW(u, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &st, &sl, NULL);
        if (st != 200) { InternetCloseHandle(u); if (st == 404) break; continue; }
        HANDLE f = CreateFileW(dst, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) { InternetCloseHandle(u); break; }
        static BYTE buf[1 << 16]; DWORD got; long long tot = 0; BOOL bad = FALSE;
        for (;;) {
            if (!InternetReadFile(u, buf, sizeof(buf), &got)) { bad = TRUE; break; }
            if (!got) break;
            tot += got; if (tot > maxSize) { bad = TRUE; break; }
            if (U_progDone >= 0 && U_progTotal > 0 && ((tot - got) >> 20) != (tot >> 20)) {
                wchar_t t[512]; long long d = U_progDone + tot;
                wsprintfW(t, TR(L"İlk açılış: program araçları indiriliyor... %%%d  (%d / %d MB). Bu yalnızca bir kez yapılır."), (int)(d * 100 / U_progTotal), (int)(d >> 20), (int)(U_progTotal >> 20));
                SetStatusText(t);
            }
            DWORD w; if (!WriteFile(f, buf, got, &w, NULL) || w != got) { bad = TRUE; break; }
        }
        CloseHandle(f); InternetCloseHandle(u);
        if (bad || tot == 0) DeleteFileW(dst); else ok = TRUE;
    }
    InternetCloseHandle(net);
    return ok;
}

static long long FSize64(const wchar_t *p) { WIN32_FILE_ATTRIBUTE_DATA fa; if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa)) return -1; return ((long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow; }

// SHA-256 (küçük harf onaltılık)
static BOOL Sha256File(const wchar_t *p, char out[65]) {
    HCRYPTPROV prov = 0; HCRYPTHASH h = 0; BOOL ok = FALSE; out[0] = 0;
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    if (CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT) && CryptCreateHash(prov, CALG_SHA_256, 0, 0, &h)) {
        static BYTE buf[1 << 20]; DWORD rd; ok = TRUE;
        while (ReadFile(f, buf, sizeof(buf), &rd, NULL) && rd) if (!CryptHashData(h, buf, rd, 0)) { ok = FALSE; break; }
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
    LARGE_INTEGER sz, pos; GetFileSizeEx(f, &sz); pos.QuadPart = sz.QuadPart - 16;
    unsigned char tr[16]; DWORD rd = 0; BOOL ok = FALSE;
    if (sz.QuadPart > 16 && SetFilePointerEx(f, pos, NULL, FILE_BEGIN) && ReadFile(f, tr, 16, &rd, NULL) && rd == 16 && !memcmp(tr + 8, U_MAGIC, 8)) {
        unsigned long long o; memcpy(&o, tr, 8);
        if ((long long)o > 0 && (long long)o < sz.QuadPart - 16) { *off = (long long)o; *len = sz.QuadPart - 16 - (long long)o; ok = TRUE; }
    }
    CloseHandle(f);
    return ok;
}

// İndirilmiş yeni programın (dst, henüz ".indiriliyor" uzantılı) sonuna bu exe'nin araç paketini ekle = yeni tam exe.
// Eskiden yeni program önce Temp klasörüne "vd_yeni_app.exe" olarak iniyordu; Temp'e exe bırakıp sonra çalıştırmak
// antivirüslerin (Bitdefender vb.) zararlı yazılım sezgilerinden biri olduğu için artık Temp'e hiç exe yazılmıyor.
static BOOL AppendPayload(const wchar_t *dst, const wchar_t *self, long long off, long long len) {
    HANDLE s = CreateFileW(self, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    HANDLE o = CreateFileW(dst, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    BOOL ok = s != INVALID_HANDLE_VALUE && o != INVALID_HANDLE_VALUE;
    static BYTE buf[1 << 20]; DWORD rd, w; unsigned long long appLen = 0;
    if (ok) { LARGE_INTEGER sz, z; z.QuadPart = 0; ok = GetFileSizeEx(o, &sz) && sz.QuadPart > 0 && SetFilePointerEx(o, z, NULL, FILE_END); appLen = (unsigned long long)sz.QuadPart; }
    if (ok) {
        LARGE_INTEGER p; p.QuadPart = off; SetFilePointerEx(s, p, NULL, FILE_BEGIN);
        long long left = len;
        while (left > 0) {
            DWORD want = left > (long long)sizeof(buf) ? (DWORD)sizeof(buf) : (DWORD)left;
            if (!ReadFile(s, buf, want, &rd, NULL) || rd != want || !WriteFile(o, buf, rd, &w, NULL) || w != rd) { ok = FALSE; break; }
            left -= rd;
        }
    }
    if (ok) { BYTE tr[16]; memcpy(tr, &appLen, 8); memcpy(tr + 8, U_MAGIC, 8); ok = WriteFile(o, tr, 16, &w, NULL) && w == 16; }
    if (s != INVALID_HANDLE_VALUE) CloseHandle(s);
    if (o != INVALID_HANDLE_VALUE) CloseHandle(o);
    if (!ok) DeleteFileW(dst);
    return ok;
}

static BOOL LooksLikeExe(const wchar_t *p) {
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); if (f == INVALID_HANDLE_VALUE) return FALSE;
    char mz[2] = { 0 }; DWORD rd = 0; ReadFile(f, mz, 2, &rd, NULL); CloseHandle(f); return rd == 2 && mz[0] == 'M' && mz[1] == 'Z';
}

static DWORD WINAPI UpdThread(LPVOID a) {
    (void)a;
    VdBackgroundThread(BELOW_NORMAL_PRIORITY_CLASS);
    if (!U_manual) Sleep(60000);   // açılışı yavaşlatmasın
    U_err[0] = 0; U_newVer[0] = 0; U_note[0] = 0; U_ready[0] = 0;
    int result = 0;   // 0 güncel, 1 hazır, 2 hata
    wchar_t tmp[MAX_PATH], man[MAX_PATH], self[MAX_PATH], dir[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp); PathJoin(man, tmp, L"vd_surum.txt");
    GetModuleFileNameW(NULL, self, MAX_PATH); lstrcpynW(dir, self, MAX_PATH); { wchar_t *b = wcsrchr(dir, L'\\'); if (b) *b = 0; }
    if (!UFetch(L"surum.txt", man, 64 * 1024)) { lstrcpyW(U_err, TR(L"Güncelleme bilgisine ulaşılamadı (internet bağlantısını kontrol et).")); result = 2; goto done; }
    {
        char txt[64 * 1024 + 1]; DWORD rd = 0; HANDLE f = CreateFileW(man, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (f == INVALID_HANDLE_VALUE) { result = 2; goto done; }
        ReadFile(f, txt, 64 * 1024, &rd, NULL); txt[rd] = 0; CloseHandle(f); DeleteFileW(man);
        char ver[32] = "", appSha[80] = "", fullSha[80] = "", note[600] = "", noteL[600] = "", noteEn[600] = ""; long long appSize = 0, pkSize = 0, fullSize = 0;
        for (char *q = txt; *q; ) {
            char *e = strchr(q, '\n'); if (e) *e = 0;
            size_t n = strlen(q); if (n && q[n - 1] == '\r') q[n - 1] = 0;
            if (!strncmp(q, "surum ", 6)) lstrcpynA(ver, q + 6, 32);
            else if (!strncmp(q, "app ", 4)) sscanf(q + 4, "%lld %64s", &appSize, appSha);
            else if (!strncmp(q, "paket ", 6)) pkSize = _atoi64(q + 6);
            else if (!strncmp(q, "tam ", 4)) sscanf(q + 4, "%lld %64s", &fullSize, fullSha);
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
        if (noteL[0]) lstrcpynA(note, noteL, 600);
        else if (!LangIsTr() && noteEn[0]) lstrcpynA(note, noteEn, 600);
        MultiByteToWideChar(CP_UTF8, 0, ver, -1, U_newVer, 32);
        MultiByteToWideChar(CP_UTF8, 0, note, -1, U_note, 400);
        for (wchar_t *c = U_newVer; *c; c++) if (!((*c >= L'0' && *c <= L'9') || *c == L'.')) { *c = 0; break; }
        if (!U_newVer[0] || VerNum(U_newVer) <= VerNum(APP_VERSION)) { result = 0; goto done; }
        wchar_t nm[64], dst[MAX_PATH], part[MAX_PATH + 16];
        _snwprintf(nm, 63, L"VideoDownloader %ls.exe", U_newVer); nm[63] = 0;
        PathJoin(dst, dir, nm); wsprintfW(part, L"%s.indiriliyor", dst);
        long long off = 0, len = 0; BOOL own = UpdOwnPayload(self, &off, &len);
        if (own && pkSize > 0 && len == pkSize && appSize > 0 && appSize < (32LL << 20)) {
            // yalnız program değişti: 2 MB'ı doğrudan programın klasörüne indir, bu bilgisayardaki araç paketini sonuna ekle
            char sh[65];
            if (!UFetch(L"app.exe", part, appSize) || FSize64(part) != appSize || !Sha256File(part, sh) || _stricmp(sh, appSha) || !LooksLikeExe(part)) {
                DeleteFileW(part); lstrcpyW(U_err, TR(L"Yeni sürüm indirilemedi ya da dosya bozuk geldi. Sonra tekrar denenecek.")); result = 2; goto done;
            }
            if (!AppendPayload(part, self, off, len)) { lstrcpyW(U_err, TR(L"Yeni sürüm diske yazılamadı (klasör yazmaya kapalı ya da disk dolu olabilir).")); result = 2; goto done; }
        } else if (fullSize > 0) {
            // araç paketi de değişti ve tam dosya yayında: tam dosya
            char sh[65];
            if (fullSize > (1LL << 30) || !UFetch(L"VideoDownloader.exe", part, fullSize) || FSize64(part) != fullSize || !Sha256File(part, sh) || _stricmp(sh, fullSha) || !LooksLikeExe(part)) {
                DeleteFileW(part); lstrcpyW(U_err, TR(L"Yeni sürüm indirilemedi ya da dosya bozuk geldi. Sonra tekrar denenecek.")); result = 2; goto done;
            }
        } else {
            // küçük program: araç paketi içinde yok, gerekirse ilk açılışta GitHub'dan iner (aynı paketse zaten bilgisayarda)
            char sh[65];
            if (appSize <= 0 || appSize >= (32LL << 20) || !UFetch(L"app.exe", part, appSize) || FSize64(part) != appSize || !Sha256File(part, sh) || _stricmp(sh, appSha) || !LooksLikeExe(part)) {
                DeleteFileW(part); lstrcpyW(U_err, TR(L"Yeni sürüm indirilemedi ya da dosya bozuk geldi. Sonra tekrar denenecek.")); result = 2; goto done;
            }
        }
        if (!MoveFileExW(part, dst, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(part); lstrcpyW(U_err, TR(L"Yeni sürüm diske yazılamadı.")); result = 2; goto done; }
        lstrcpynW(U_ready, dst, MAX_PATH);
        SaveSetting(L"GuncellemeHazir", dst); SaveSettingInt(L"GuncellemeSurum", VerNum(U_newVer)); SaveSettingInt(L"GuncellemeDeneme", 0);
        result = 1;
    }
done:
    {
        FILETIME ft; GetSystemTimeAsFileTime(&ft);
        if (result != 2) SaveSettingInt(L"GuncellemeGunu", (int)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 864000000000ULL));
    }
#ifdef VD_TEST
    { char b[600], *u1 = ToUtf8(U_newVer), *u2 = ToUtf8(U_err), *u3 = ToUtf8(U_ready); snprintf(b, sizeof b, "UPD sonuc=%d surum=%s hata=%s hazir=%s", result, u1, u2, u3); TestLog(b); free(u1); free(u2); free(u3); }
#endif
    PostMessageW(g_hwnd, WM_APP_UPD, (WPARAM)result, (LPARAM)U_manual);
    U_manual = 0;
    InterlockedExchange(&U_busy, 0);
    return 0;
}

// Açılışta (günde en fazla bir kez) ya da kullanıcı isteyince
void UpdCheck(BOOL manual) {
    if (!U_base[0]) { if (manual) Msg(NULL, TR(L"Güncelleme yeri henüz ayarlanmadı."), MB_ICONINFORMATION); return; }
    if (!manual) {
        if (!GetSettingInt(L"OtoGuncelle", 1)) return;
        FILETIME ft; GetSystemTimeAsFileTime(&ft);
        int today = (int)((((ULONGLONG)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 864000000000ULL);
        if (GetSettingInt(L"GuncellemeGunu", 0) == today) return;
    }
    if (InterlockedExchange(&U_busy, 1)) { if (manual) SetStatusText(TR(L"Güncelleme zaten denetleniyor...")); return; }
    U_manual = manual;
    if (manual) SetStatusText(TR(L"Güncelleme denetleniyor..."));
    HANDLE t = CreateThread(NULL, 0, UpdThread, NULL, 0, NULL); if (t) CloseHandle(t); else InterlockedExchange(&U_busy, 0);
}

// Yeni sürümü başlat, bu programı kapat
static void UpdRestart(const wchar_t *exe) {
    wchar_t self[MAX_PATH], cmd[MAX_PATH * 2 + 40]; GetModuleFileNameW(NULL, self, MAX_PATH);
    _snwprintf(cmd, MAX_PATH * 2 + 39, L"\"%ls\" --guncellendi \"%ls\"", exe, self); cmd[MAX_PATH * 2 + 39] = 0;
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { Msg(NULL, TR(L"Yeni sürüm başlatılamadı. Program bir dahaki açılışta tekrar dener."), MB_ICONWARNING); return; }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
}
#ifdef VD_TEST
void UpdTestRestart(void) { if (U_ready[0]) UpdRestart(U_ready); }
#endif

void UpdOnMsg(WPARAM w, LPARAM l) {
    int result = (int)w; BOOL manual = (BOOL)l;
    if (result == 0) { if (manual) { wchar_t t[256]; wsprintfW(t, TR(L"Program güncel (sürüm %s)."), APP_VERSION); SetStatusText(t); Msg(NULL, t, MB_ICONINFORMATION); } return; }
    if (result == 2) { if (manual) Msg(NULL, U_err[0] ? U_err : TR(L"Güncelleme denetlenemedi."), MB_ICONWARNING); return; }
    wchar_t t[700];
    BOOL busy = RecBusy() || DlActiveCount() > 0 || EdBusy();
    if (busy && !manual) {
        _snwprintf(t, 699, TR(L"VideoDownloader %ls hazır. Programı bir dahaki açışında yeni sürüm açılacak."), U_newVer); t[699] = 0;
        SetStatusText(t); return;
    }
#ifdef VD_TEST
    SetStatusText(L"Test: güncelleme hazır (UPDRESTART ile geçilir)."); return;
#endif
    _snwprintf(t, 699, TR(L"VideoDownloader'ın yeni sürümü hazır: %ls\n\n%ls%lsŞimdi yeniden başlatılıp yeni sürüme geçilsin mi?\n(Hayır dersen bir dahaki açılışta geçilir.)"),
               U_newVer, U_note, U_note[0] ? L"\n\n" : L""); t[699] = 0;
    if (Msg(NULL, t, MB_YESNO | MB_ICONINFORMATION) == IDYES) {
        if (RecBusy() || DlActiveCount() > 0 || EdBusy()) { Msg(NULL, TR(L"Önce kaydı, indirmeleri ya da dışa aktarmayı bitir; sonra programı kapatıp açman yeterli."), MB_ICONINFORMATION); return; }
        UpdRestart(U_ready);
    }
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
    SaveSettingInt(L"GuncellemeDeneme", tries + 1);   // yeni sürüm açılamıyorsa sonsuza dek denemesin
    wchar_t cmd[MAX_PATH * 2 + 40]; _snwprintf(cmd, MAX_PATH * 2 + 39, L"\"%ls\" --guncellendi \"%ls\"", p, self); cmd[MAX_PATH * 2 + 39] = 0;
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi;
    if (!CreateProcessW(p, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return FALSE;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return TRUE;
}
// 3) Yeni sürüm sorunsuz açıldı: eski exe'yi Geri Dönüşüm Kutusu'na gönder, bekleyen güncelleme kaydını temizle
static DWORD WINAPI UpdCleanupThread(LPVOID a) {
    wchar_t *old = (wchar_t *)a; Sleep(3000);
    wchar_t self[MAX_PATH]; GetModuleFileNameW(NULL, self, MAX_PATH);
    const wchar_t *nm = wcsrchr(old, L'\\'); nm = nm ? nm + 1 : old;
    size_t n = wcslen(nm);
    // yalnız bir VideoDownloader exe'si ve bu exe'nin kendisi değilse
    if (lstrcmpiW(old, self) && !_wcsnicmp(nm, L"VideoDownloader", 15) && n > 4 && !lstrcmpiW(nm + n - 4, L".exe") && FileExists(old)) {
        for (int i = 0; i < 10; i++) {
            wchar_t from[MAX_PATH + 2]; memset(from, 0, sizeof(from)); lstrcpynW(from, old, MAX_PATH);
            SHFILEOPSTRUCTW op; memset(&op, 0, sizeof(op));
            op.wFunc = FO_DELETE; op.pFrom = from; op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
            if (SHFileOperationW(&op) == 0 && !FileExists(old)) break;
            Sleep(2000);   // eski sürümün oynatıcısı hâlâ açık olabilir
        }
    }
    free(old);
    return 0;
}
void UpdAfterStart(const wchar_t *oldExe) {
    wchar_t p[MAX_PATH] = L"", self[MAX_PATH]; GetModuleFileNameW(NULL, self, MAX_PATH);
    GetPrivateProfileStringW(L"Ayarlar", L"GuncellemeHazir", L"", p, MAX_PATH, g_ini);
    if (p[0] && !lstrcmpiW(p, self)) { SaveSetting(L"GuncellemeHazir", NULL); SaveSettingInt(L"GuncellemeDeneme", 0); }
    if (oldExe && oldExe[0]) {
        wchar_t t[300]; wsprintfW(t, TR(L"VideoDownloader %s sürümüne güncellendi."), APP_VERSION); SetStatusText(t);
        HANDLE th = CreateThread(NULL, 0, UpdCleanupThread, _wcsdup(oldExe), 0, NULL); if (th) CloseHandle(th);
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
    static char txt[64 * 1024 + 1]; DWORD rd = 0; HANDLE f = CreateFileW(man, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    ReadFile(f, txt, 64 * 1024, &rd, NULL); txt[rd] = 0; CloseHandle(f); DeleteFileW(man);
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
    long long sum = 0; for (int i = 0; i < np; i++) { sum += sizes[i]; for (char *c = names[i]; *c; c++) if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '_')) { lstrcpynW(err, TR(L"Paket bilgisi hatalı."), errCap); return FALSE; } }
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
    CloseHandle(o); U_progDone = -1;
    if (ok) { char sh[65]; ok = FSize64(zipOut) == total && Sha256File(zipOut, sh) && !_stricmp(sh, allSha); }
    if (!ok) { DeleteFileW(zipOut); lstrcpynW(err, TR(L"Program araçları indirilemedi ya da bozuk geldi. İnternet bağlantını kontrol edip programı yeniden aç."), errCap); }
    else SetStatusText(TR(L"İlk açılış: program araçları açılıyor..."));
    return ok;
}
