// VideoDownloader - YouTube için JavaScript motoru (Deno, MIT, https://deno.com)
// yt-dlp artık YouTube'un bütün biçimlerini görebilmek için bir JavaScript motoru istiyor. Deno yoksa yüksek çözünürlüklü
// biçimler zamanla görünmez olur. İlk açılıştan bir süre sonra arka planda bir kez indirilir: %LOCALAPPDATA%\VideoDownloader\deno
#include "common.h"
#include <wininet.h>

static const wchar_t *DENO_URL = L"https://github.com/denoland/deno/releases/download/v2.9.9/deno-x86_64-pc-windows-msvc.zip";
// Reviewed immutable release inputs. Update together when changing Deno versions.
#define DENO_BYTES 44360302LL
#define DENO_ARCHIVE_SHA "efdeb5d780faba02b4af2dddaaae6b360c188f97f0e43774df56e0240b7aeade"
#define DENO_EXE_SHA "0c4af03c7512cd49fb3133539a75d4df13359ea4dc60fbf0029c8303ec061b88"

static BOOL DenoMatches(const wchar_t *path, const char *expected) {
    char digest[65];
    return Sha256File(path, digest) && !strcmp(digest, expected);
}
static volatile LONG D_busy = 0;
static void DenoDir(wchar_t *out) {
    wchar_t *la = NULL; out[0] = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) { if (wcslen(la) + 50 < MAX_PATH) PathJoin(out, la, L"VideoDownloader\\deno\\2.9.9"); CoTaskMemFree(la); }
}
BOOL DenoPath(wchar_t *out) { wchar_t d[MAX_PATH]; DenoDir(d); if (!d[0]) return FALSE; PathJoin(out, d, L"deno.exe"); return FileExists(out) && DenoMatches(out, DENO_EXE_SHA); }

static DWORD DenoRun(const wchar_t *cmd, const wchar_t *cwd) {
    STARTUPINFOW si = { sizeof(si) }; PROCESS_INFORMATION pi; static wchar_t cl[MAX_PATH * 4]; lstrcpynW(cl, cmd, MAX_PATH * 4);
    if (!CreateProcessW(NULL, cl, NULL, NULL, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, NULL, cwd, &si, &pi)) return 1;
    WaitForSingleObject(pi.hProcess, 300000); DWORD c = 1; GetExitCodeProcess(pi.hProcess, &c); CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return c;
}
static DWORD WINAPI DenoThread(LPVOID a) {
    (void)a;
    Sleep(45000);
    wchar_t current[MAX_PATH];
    if (DenoPath(current)) goto out;
    wchar_t dir[MAX_PATH], zip[MAX_PATH], exe[MAX_PATH]; DenoDir(dir); if (!dir[0]) goto out;
    SHCreateDirectoryExW(NULL, dir, NULL);
    PathJoin(zip, dir, L"deno-2.9.9.zip");
    HINTERNET net = InternetOpenW(L"VideoDownloader", INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0); if (!net) goto out;
    HANDLE f = CreateFileW(zip, GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { InternetCloseHandle(net); goto out; }
    LARGE_INTEGER fs; GetFileSizeEx(f, &fs); long long tot = fs.QuadPart, size = 0; SetFilePointer(f, 0, NULL, FILE_END);
    static BYTE buf[1 << 16]; DWORD got; BOOL ok = FALSE;
    for (int att = 0; att < 10 && !ok; att++) {
        wchar_t hdr[80] = L""; if (tot > 0) swprintf(hdr, 80, L"Range: bytes=%lld-\r\n", tot);
        HINTERNET u = InternetOpenUrlW(net, DENO_URL, hdr[0] ? hdr : NULL, hdr[0] ? (DWORD)-1 : 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
        if (!u) { Sleep(10000); continue; }
        DWORD st = 0, sl = sizeof(st); HttpQueryInfoW(u, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &st, &sl, NULL);
        long long cl = 0; { wchar_t c[32]; DWORD cs = sizeof(c); if (HttpQueryInfoW(u, HTTP_QUERY_CONTENT_LENGTH, c, &cs, NULL)) cl = _wtoi64(c); }
        if (st == 416 && tot == DENO_BYTES) { InternetCloseHandle(u); ok = TRUE; break; }
        if (st == 200) { if (tot > 0) { SetFilePointer(f, 0, NULL, FILE_BEGIN); SetEndOfFile(f); tot = 0; } size = cl; }
        else if (st == 206) size = cl > 0 ? tot + cl : 0;
        else { InternetCloseHandle(u); Sleep(10000); continue; }
        BOOL broke = FALSE;
        for (;;) {
            if (!InternetReadFile(u, buf, sizeof(buf), &got)) { broke = TRUE; break; }
            if (!got) break;
            if (tot > DENO_BYTES - got) { broke = TRUE; att = 99; break; }
            DWORD w; if (!WriteFile(f, buf, got, &w, NULL) || w != got) { broke = TRUE; att = 99; break; }
            tot += got;
        }
        InternetCloseHandle(u);
        if (!broke && (size <= 0 || tot >= size)) ok = TRUE; else Sleep(5000);
    }
    CloseHandle(f); InternetCloseHandle(net);
    if (!ok || tot != DENO_BYTES || !DenoMatches(zip, DENO_ARCHIVE_SHA)) {
        if (tot >= DENO_BYTES || ok) DeleteFileW(zip);
        goto out;
    }
    { wchar_t sys[MAX_PATH], cmd[MAX_PATH * 3]; GetSystemDirectoryW(sys, MAX_PATH);
      wsprintfW(cmd, L"\"%s\\tar.exe\" -xf \"%s\" -C \"%s\"", sys, zip, dir); DenoRun(cmd, dir);
      if (!DenoPath(exe)) ShellUnzip(zip, dir);
      DeleteFileW(zip); }
#ifdef VD_TEST
    { char b[80]; snprintf(b, sizeof b, "DENO hazir=%d", DenoPath(exe)); TestLog(b); }
#endif
out:
    InterlockedExchange(&D_busy, 0);
    return 0;
}
// açılışta çağrılır: Deno yoksa (ve kullanıcı kapatmadıysa) arka planda bir kez indir
void DenoEnsure(void) {
    if (!GetSettingInt(L"DenoKur2", 1) || InterlockedExchange(&D_busy, 1)) return;
    HANDLE h = CreateThread(NULL, 0, DenoThread, NULL, 0, NULL); if (h) CloseHandle(h); else InterlockedExchange(&D_busy, 0);
}
