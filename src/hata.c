// VideoDownloader - hata raporları
// Çökme (yakalanmamış istisna), donma (ana pencere 12 sn yanıt vermezse) ve programın gösterdiği önemli hatalar
// (kayıt, dışa aktarma, oynatıcı) %LOCALAPPDATA%\VideoDownloader\hatalar klasörüne rapor olarak yazılır.
// Kullanıcı izin verirse (HataRaporu ayarı: 0 sor, 1 sormadan gönder, 2 gönderme) Sentry'ye gönderilir.
// Çökme ve donmada bir minidump (.dmp) eklenir; videolar ve kişisel dosyalar gönderilmez.
#include "common.h"
#include <commctrl.h>
#include <wininet.h>
#include <dbghelp.h>

// Sentry projesinin DSN'i (gizli değildir; yalnızca raporların hangi projeye gideceğini belirtir). Boşsa raporlar yalnızca bilgisayarda kalır.
#define SENTRY_DSN L"https://6baacb757e51d23bcbf81ee5c4b3bc33@o4512594948128768.ingest.de.sentry.io/4512594985025616"

typedef BOOL (WINAPI *MiniDumpWriteDumpFn)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
static MiniDumpWriteDumpFn H_dump = NULL;
static wchar_t H_dsn[300] = SENTRY_DSN;
static void DsnLoad(void) {   // test derlemesinde DSN ayarlardan da verilebilir (HATADSN test komutu)
#ifdef VD_TEST
    if (!H_dsn[0] && g_ini[0]) GetPrivateProfileStringW(L"Ayarlar", L"TestDsn", L"", H_dsn, 300, g_ini);
#endif
}
static wchar_t H_dir[MAX_PATH], H_self[MAX_PATH], H_gpu[300], H_win[64];
static int H_surec = 0;              // 0 ana program, 1 oynatıcı süreci, 2 rapor süreci
static DWORD H_start = 0, H_mainTid = 0;
static volatile LONG H_busy = 0;
static HWND H_wnd = NULL;

static void HataSetFilter(void);
const wchar_t *StatusTextNow(void);   // main.c

// ---------- yardımcılar ----------
static void GpuNames(wchar_t *out, int cap) {
    out[0] = 0;
    DISPLAY_DEVICEW dd; dd.cb = sizeof dd;
    for (DWORD i = 0; EnumDisplayDevicesW(NULL, i, &dd, 0) && i < 16; i++, dd.cb = sizeof dd) {
        if (!dd.DeviceString[0] || wcsstr(out, dd.DeviceString)) continue;
        if (out[0] && (int)(wcslen(out) + wcslen(dd.DeviceString) + 3) < cap) wcscat(out, L"; ");
        if ((int)(wcslen(out) + wcslen(dd.DeviceString) + 1) < cap) wcscat(out, dd.DeviceString);
    }
}
static void WinVersion(wchar_t *out) {
    typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOW *);
    OSVERSIONINFOW v = { sizeof v };
    RtlGetVersionFn f = (RtlGetVersionFn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    if (f && !f(&v)) wsprintfW(out, L"%lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    else lstrcpyW(out, L"?");
}
static void Utf8Write(HANDLE f, const wchar_t *s) {
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, NULL, 0, NULL, NULL);
    if (n <= 1) return;
    char *b = (char *)malloc((size_t)n); if (!b) return;
    WideCharToMultiByte(CP_UTF8, 0, s, -1, b, n, NULL, NULL);
    DWORD wr; WriteFile(f, b, (DWORD)(n - 1), &wr, NULL); free(b);
}
// "anahtar=değer" satırı; değerdeki satır sonları boşluğa çevrilir
static void Line(HANDLE f, const wchar_t *k, const wchar_t *v) {
    wchar_t t[1200]; _snwprintf(t, 1190, L"%s=%s", k, v ? v : L""); t[1190] = 0;
    for (wchar_t *p = t; *p; p++) if (*p == L'\r' || *p == L'\n') *p = L' ';
    wcscat(t, L"\r\n");
    Utf8Write(f, t);
}
// rapor adı: hatalar\<tür>-YYYYMMDD-HHMMSS-<pid>
static void NewBase(wchar_t *base, const wchar_t *tur) {
    SYSTEMTIME st; GetLocalTime(&st);
    wsprintfW(base, L"%s\\%s-%04d%02d%02d-%02d%02d%02d-%lu", H_dir, tur, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId());
}
// raporun ortak satırları
static HANDLE WriteHeader(const wchar_t *base, const wchar_t *tur, const wchar_t *mesaj) {
    wchar_t p[MAX_PATH + 8]; wsprintfW(p, L"%s.txt", base);
    HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return f;
    SYSTEMTIME st; GetLocalTime(&st); wchar_t t[64]; wsprintfW(t, L"%04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    wchar_t up[32]; wsprintfW(up, L"%lu", (GetTickCount() - H_start) / 1000);
    Line(f, L"tur", tur); Line(f, L"zaman", t); Line(f, L"surum", APP_VERSION);
#ifdef VD_TEST
    Line(f, L"derleme", L"test");
#else
    Line(f, L"derleme", L"surum");
#endif
    Line(f, L"surec", H_surec ? L"oynatici" : L"ana"); Line(f, L"dil", LangCode(LangCur()));
    Line(f, L"windows", H_win); Line(f, L"ekran_karti", H_gpu); Line(f, L"calisma_suresi_sn", up);
    if (!H_surec) Line(f, L"durum_cubugu", StatusTextNow());
    if (mesaj) Line(f, L"mesaj", mesaj);
    return f;
}
static void WriteDump(const wchar_t *base, EXCEPTION_POINTERS *ep, DWORD tid) {
    if (!H_dump) return;
    wchar_t p[MAX_PATH + 8]; wsprintfW(p, L"%s.dmp", base);
    HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    MINIDUMP_EXCEPTION_INFORMATION mei = { tid, ep, FALSE };
    H_dump(GetCurrentProcess(), GetCurrentProcessId(), f, (MINIDUMP_TYPE)(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpWithIndirectlyReferencedMemory),
           ep ? &mei : NULL, NULL, NULL);
    CloseHandle(f);
}
static void ModuleOffset(void *addr, wchar_t *out) {
    HMODULE m = NULL; wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)addr, &m) && m) {
        GetModuleFileNameW(m, name, MAX_PATH);
        const wchar_t *b = wcsrchr(name, L'\\'); wsprintfW(out, L"%s+0x%I64X", b ? b + 1 : name, (unsigned long long)((char *)addr - (char *)m));
    } else wsprintfW(out, L"0x%I64X", (unsigned long long)(ULONG_PTR)addr);
}

// Yığında programın kendi kodunu gösteren adresleri bul (sembolsüz yığın taraması). Rapor "yigin=" satırına
// exe+ofset listesi yazar; geliştirici bunları o sürümün app.pdb dosyasıyla satır numarasına çevirir.
static void StackScan(const CONTEXT *c, wchar_t *out, int cap) {
    out[0] = 0;
    if (!c) return;
    unsigned char *base = (unsigned char *)GetModuleHandleW(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
    ULONG_PTR lo = 0, hi = 0;
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (!memcmp(sec[i].Name, ".text", 5)) { lo = (ULONG_PTR)base + sec[i].VirtualAddress; hi = lo + sec[i].Misc.VirtualSize; }
    if (!lo) return;
    int n = 0, len = 0;
    if (c->Rip >= lo && c->Rip < hi) { len += _snwprintf(out + len, cap - len - 1, L"0x%I64X", (unsigned long long)(c->Rip - (ULONG_PTR)base)); n++; }
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery((void *)(ULONG_PTR)c->Rsp, &mi, sizeof mi) || mi.State != MEM_COMMIT) return;
    ULONG_PTR end = (ULONG_PTR)mi.BaseAddress + mi.RegionSize, sp = c->Rsp & ~(ULONG_PTR)7;
    if (end - sp > 256 * 1024) end = sp + 256 * 1024;
    for (; sp + 8 <= end && n < 16 && len < cap - 24; sp += 8) {
        ULONG_PTR v = *(ULONG_PTR *)sp;
        if (v >= lo && v < hi) { len += _snwprintf(out + len, cap - len - 1, n ? L",0x%I64X" : L"0x%I64X", (unsigned long long)(v - (ULONG_PTR)base)); n++; }
    }
    out[cap - 1] = 0;
}

// ---------- çökme ----------
static LONG WINAPI CrashFilter(EXCEPTION_POINTERS *ep) {
    if (InterlockedExchange(&H_busy, 1)) return EXCEPTION_EXECUTE_HANDLER;
    wchar_t base[MAX_PATH]; NewBase(base, L"cokme");
    WriteDump(base, ep, GetCurrentThreadId());
    HANDLE f = WriteHeader(base, L"cokme", NULL);
    if (f != INVALID_HANDLE_VALUE) {
        wchar_t k[32], y[MAX_PATH + 40];
        wsprintfW(k, L"0x%08lX", ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionCode : 0);
        ModuleOffset(ep && ep->ExceptionRecord ? ep->ExceptionRecord->ExceptionAddress : NULL, y);
        Line(f, L"kod", k); Line(f, L"yer", y);
        wchar_t yg[600]; StackScan(ep ? ep->ContextRecord : NULL, yg, 600); Line(f, L"yigin", yg);
        CloseHandle(f);
    }
    // ayrı bir süreç kullanıcıya sorar ve gönderir (çöken süreçte pencere açmak güvenli değil)
    wchar_t cmd[MAX_PATH * 2 + 32]; wsprintfW(cmd, L"\"%s\" --hata \"%s\"", H_self, base);
    STARTUPINFOW si = { sizeof si }; PROCESS_INFORMATION pi;
    if (CreateProcessW(H_self, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    return EXCEPTION_EXECUTE_HANDLER;
}
static void HataSetFilter(void) { SetUnhandledExceptionFilter(CrashFilter); }
void HataYenidenKur(void) { HataSetFilter(); }   // bazı DLL'ler (mpv, MLT/Qt) yüklenirken kendi filtrelerini kurabilir

// ---------- donma izleyici ----------
static DWORD WINAPI HangWatch(LPVOID p) {
    (void)p;
    int hung = 0; DWORD t0 = 0; BOOL dumped = FALSE; wchar_t base[MAX_PATH] = L"";
    for (;;) {
        Sleep(1000);
        if (!H_wnd || !IsWindow(H_wnd) || !IsWindowVisible(H_wnd)) { t0 = 0; continue; }   // kapanırken pencere gizlenir: kapanış işleri donma sayılmaz
        DWORD_PTR r;
        if (SendMessageTimeoutW(H_wnd, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &r)) {
            if (dumped) {   // program kendine geldi: süreyi yaz, ana pencereye bildir
                wchar_t p2[MAX_PATH + 8]; wsprintfW(p2, L"%s.txt", base);
                HANDLE f = CreateFileW(p2, FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL);
                if (f != INVALID_HANDLE_VALUE) { wchar_t s[32]; wsprintfW(s, L"%d", hung); Line(f, L"donma_suresi_sn", s); CloseHandle(f); }
                static wchar_t done[MAX_PATH]; lstrcpynW(done, base, MAX_PATH);
                PostMessageW(H_wnd, WM_APP_HATA, 1, (LPARAM)done);
            }
            t0 = 0; dumped = FALSE; continue;
        }
        DWORD now = GetTickCount();
        if (!t0) t0 = now - 2000;   // ilk zaman aşımı 2 sn sürdü
        hung = (int)((now - t0) / 1000);
        if (hung >= 12 && !dumped && H_mainTid) {
            dumped = TRUE;
            NewBase(base, L"donma");
            // ana iş parçacığının o anki yerini "istisna" gibi kaydet: rapor donmanın olduğu satırı gösterir
            HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, H_mainTid);
            CONTEXT ctx; memset(&ctx, 0, sizeof ctx); ctx.ContextFlags = CONTEXT_FULL;
            EXCEPTION_RECORD er; memset(&er, 0, sizeof er);
            EXCEPTION_POINTERS ep = { &er, &ctx };
            BOOL ok = FALSE;
            if (th) {
                if (SuspendThread(th) != (DWORD)-1) {   // yalnızca yerini okumak için çok kısa durdur (döküm yazılırken durdurulmuş kalmasın)
                    ok = GetThreadContext(th, &ctx);
                    ResumeThread(th);
                }
                CloseHandle(th);
                er.ExceptionCode = 0xDEAD0001; er.ExceptionAddress = (void *)(ULONG_PTR)ctx.Rip;
                WriteDump(base, ok ? &ep : NULL, H_mainTid);
            }
            HANDLE f = WriteHeader(base, L"donma", NULL);
            if (f != INVALID_HANDLE_VALUE) {
                wchar_t y[MAX_PATH + 40] = L"?"; if (ok) ModuleOffset((void *)(ULONG_PTR)ctx.Rip, y);
                Line(f, L"kod", L"0xDEAD0001"); Line(f, L"yer", y);
                wchar_t yg[600]; StackScan(ok ? &ctx : NULL, yg, 600); Line(f, L"yigin", yg);
                CloseHandle(f);
            }
        }
    }
    return 0;
}
void HataIzle(HWND h) {
    H_wnd = h; H_mainTid = GetCurrentThreadId();
    HANDLE t = CreateThread(NULL, 0, HangWatch, NULL, 0, NULL); if (t) CloseHandle(t);
}

// ---------- başlangıç ----------
void HataInit(int surec) {
    H_surec = surec; H_start = GetTickCount();
    GetModuleFileNameW(NULL, H_self, MAX_PATH);
    wchar_t *la = NULL;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, NULL, &la))) { wsprintfW(H_dir, L"%s\\VideoDownloader\\hatalar", la); CoTaskMemFree(la); SHCreateDirectoryExW(NULL, H_dir, NULL); }
    HMODULE d = LoadLibraryExW(L"dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (d) H_dump = (MiniDumpWriteDumpFn)(void *)GetProcAddress(d, "MiniDumpWriteDump");
    GpuNames(H_gpu, 300); WinVersion(H_win);
    if (surec != 2) HataSetFilter();
    // Windows, zamanlayıcı ve pencere geri çağrılarında oluşan çökmeleri varsayılan olarak sessizce yutar; program bozuk durumda
    // çalışmaya devam eder ve hata hiç görünmez. Bunu kapat: çökme yakalayıcıya ulaşsın ve raporlansın.
    { BOOL no = FALSE; SetUserObjectInformationW(GetCurrentProcess(), 7 /* UOI_TIMERPROC_EXCEPTION_SUPPRESSION */, &no, sizeof no); }
    { typedef BOOL (WINAPI *GetPolFn)(LPDWORD); typedef BOOL (WINAPI *SetPolFn)(DWORD);
      HMODULE k = GetModuleHandleW(L"kernel32.dll"); DWORD fl = 0;
      GetPolFn g = (GetPolFn)(void *)GetProcAddress(k, "GetProcessUserModeExceptionPolicy");
      SetPolFn st = (SetPolFn)(void *)GetProcAddress(k, "SetProcessUserModeExceptionPolicy");
      if (g && st && g(&fl)) st(fl & ~1u /* PROCESS_CALLBACK_FILTER_ENABLED */); }   // 2: rapor gönderen küçük süreç (kendisi çökerse yeni süreç açılmasın)
}

// ---------- programın gösterdiği hatalar ----------
static void AskAndSend(const wchar_t *base, int tur);
void HataBildir(const wchar_t *mesaj, const wchar_t *ayrinti) {
    if (!H_dir[0] || GetSettingInt(L"HataRaporu", 0) == 2) return;
    wchar_t base[MAX_PATH]; NewBase(base, L"hata");
    HANDLE f = WriteHeader(base, L"hata", mesaj);
    if (f == INVALID_HANDLE_VALUE) return;
    if (ayrinti && ayrinti[0]) { Utf8Write(f, L"---\r\n"); Utf8Write(f, ayrinti); Utf8Write(f, L"\r\n"); }
    CloseHandle(f);
    AskAndSend(base, 2);
}

// ---------- Sentry'ye gönderme ----------
static BOOL ParseDsn(wchar_t *key, wchar_t *host, wchar_t *proj) {
    DsnLoad();
    const wchar_t *d = H_dsn, *a = wcsstr(d, L"://"); if (!a) return FALSE; a += 3;
    const wchar_t *at = wcschr(a, L'@'); if (!at || at - a >= 64) return FALSE;
    lstrcpynW(key, a, (int)(at - a) + 1);
    const wchar_t *sl = wcschr(at + 1, L'/'); if (!sl || sl - at - 1 >= 200) return FALSE;
    lstrcpynW(host, at + 1, (int)(sl - at - 1) + 1);
    const wchar_t *pr = wcsrchr(d, L'/'); if (!pr || !pr[1]) return FALSE;
    lstrcpynW(proj, pr + 1, 32);
    return key[0] && host[0] && proj[0];
}
typedef struct { char *p; size_t n, cap; } Buf;
static void BAdd(Buf *b, const void *d, size_t n) {
    if (b->n + n + 1 > b->cap) { size_t c = (b->cap ? b->cap * 2 : 65536); while (c < b->n + n + 1) c *= 2; char *q = (char *)realloc(b->p, c); if (!q) return; b->p = q; b->cap = c; }
    memcpy(b->p + b->n, d, n); b->n += n; b->p[b->n] = 0;
}
static void BStr(Buf *b, const char *s) { BAdd(b, s, strlen(s)); }
static void BField(Buf *b, const char *bnd, const char *name, const char *val) {
    BStr(b, "--"); BStr(b, bnd); BStr(b, "\r\nContent-Disposition: form-data; name=\""); BStr(b, name); BStr(b, "\"\r\n\r\n"); BStr(b, val); BStr(b, "\r\n");
}
static char *ReadAll(const wchar_t *p, DWORD *len, DWORD max) {
    HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    DWORD sz = GetFileSize(f, NULL); if (sz == INVALID_FILE_SIZE || sz > max) { CloseHandle(f); return NULL; }
    char *b = (char *)malloc(sz + 1); DWORD rd = 0;
    if (b && ReadFile(f, b, sz, &rd, NULL)) { b[rd] = 0; *len = rd; } else { free(b); b = NULL; }
    CloseHandle(f); return b;
}
// raporun "anahtar=değer" satırından değeri al
static BOOL Val(const char *txt, const char *k, char *out, int cap) {
    size_t kl = strlen(k); out[0] = 0;
    for (const char *p = txt; p && *p; ) {
        if (!strncmp(p, k, kl) && p[kl] == '=') { const char *e = p + kl + 1; int i = 0; while (*e && *e != '\r' && *e != '\n' && i < cap - 1) out[i++] = *e++; out[i] = 0; return TRUE; }
        if (!strncmp(p, "---", 3)) break;
        p = strchr(p, '\n'); if (p) p++;
    }
    return FALSE;
}
static void JsonEsc(Buf *b, const char *s) {
    BStr(b, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s; char t[8];
        if (c == '"' || c == '\\') { t[0] = '\\'; t[1] = (char)c; BAdd(b, t, 2); }
        else if (c == '\n') BStr(b, "\\n"); else if (c == '\r') {} else if (c == '\t') BStr(b, "\\t");
        else if (c < 0x20) { snprintf(t, sizeof t, "\\u%04x", c); BStr(b, t); }
        else BAdd(b, &c, 1);
    }
    BStr(b, "\"");
}
static int HttpPost(const wchar_t *host, const wchar_t *path, const wchar_t *hdrs, const char *body, DWORD len) {
    int code = 0;
    HINTERNET net = InternetOpenW(L"VideoDownloader/" APP_VERSION, INTERNET_OPEN_TYPE_PRECONFIG, NULL, NULL, 0);
    if (!net) return 0;
    DWORD to = 30000; InternetSetOptionW(net, INTERNET_OPTION_CONNECT_TIMEOUT, &to, sizeof to); InternetSetOptionW(net, INTERNET_OPTION_SEND_TIMEOUT, &to, sizeof to); InternetSetOptionW(net, INTERNET_OPTION_RECEIVE_TIMEOUT, &to, sizeof to);
    HINTERNET c = InternetConnectW(net, host, INTERNET_DEFAULT_HTTPS_PORT, NULL, NULL, INTERNET_SERVICE_HTTP, 0, 0);
    if (c) {
        HINTERNET r = HttpOpenRequestW(c, L"POST", path, NULL, NULL, NULL, INTERNET_FLAG_SECURE | INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_NO_COOKIES | INTERNET_FLAG_NO_UI, 0);
        if (r) {
            if (HttpSendRequestW(r, hdrs, (DWORD)-1, (void *)body, len)) {
                DWORD v = 0, sz = sizeof v;
                if (HttpQueryInfoW(r, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &v, &sz, NULL)) code = (int)v;
                char sink[1024]; DWORD rd; BOOL first = TRUE;
                while (InternetReadFile(r, sink, sizeof sink - 1, &rd) && rd) {
#ifdef VD_TEST
                    if (first) { sink[rd < 400 ? rd : 400] = 0; char t[480]; snprintf(t, sizeof t, "HATA yanit %d: %s", code, sink); TestLog(t); }
#endif
                    first = FALSE;
                }
                (void)first;
            }
            InternetCloseHandle(r);
        }
        InternetCloseHandle(c);
    }
    InternetCloseHandle(net);
    return code;
}
static void InstallId(char *out) {   // rastgele kurulum numarası: kaç farklı bilgisayarda aynı hatanın olduğunu saymak için (kişisel bilgi değildir)
    wchar_t v[48] = L""; GetPrivateProfileStringW(L"Ayarlar", L"KurulumNo", L"", v, 48, g_ini);
    if (!v[0]) { GUID g; CoCreateGuid(&g); wsprintfW(v, L"%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x", g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]); SaveSetting(L"KurulumNo", v); }
    WideCharToMultiByte(CP_UTF8, 0, v, -1, out, 48, NULL, NULL);
}
// bir raporu gönder; başarılıysa dosyalarını sil
static BOOL SendReport(const wchar_t *base) {
    wchar_t key[64], host[200], proj[32];
    if (!ParseDsn(key, host, proj)) return FALSE;
    wchar_t tp[MAX_PATH + 8], dp[MAX_PATH + 8]; wsprintfW(tp, L"%s.txt", base); wsprintfW(dp, L"%s.dmp", base);
    DWORD tl = 0, dl = 0; char *txt = ReadAll(tp, &tl, 1 << 20); if (!txt) return FALSE;
    char *dmp = ReadAll(dp, &dl, 30 << 20);
    char tur[32], ver[32], der[16], sur[16], dil[8], win[64], gpu[300], kod[32], yer[300], msg[1200], id[48];
    Val(txt, "tur", tur, 32); Val(txt, "surum", ver, 32); Val(txt, "derleme", der, 16); Val(txt, "surec", sur, 16); Val(txt, "dil", dil, 8);
    Val(txt, "windows", win, 64); Val(txt, "ekran_karti", gpu, 300); Val(txt, "kod", kod, 32); Val(txt, "yer", yer, 300); Val(txt, "mesaj", msg, 1200);
    InstallId(id);
    char rel[64]; snprintf(rel, sizeof rel, "videodownloader@%s", ver);
    Buf b = { 0 }; int code = 0;
    if (dmp) {   // çökme ve donma: minidump uç noktası
        char bnd[40]; snprintf(bnd, sizeof bnd, "----vdsinir%08lx", GetTickCount());
        // olay bilgileri tek bir JSON "sentry" alanında; aynı yerdeki çökmeler aynı sorun altında toplansın diye parmak izi
        char yg[700]; Val(txt, "yigin", yg, sizeof yg);
        char ilk[40] = ""; { const char *cm = strchr(yg, ','); size_t l = cm ? (size_t)(cm - yg) : strlen(yg); if (l < sizeof ilk) { memcpy(ilk, yg, l); ilk[l] = 0; } }
        Buf j = { 0 };
        BStr(&j, "{\"release\":"); JsonEsc(&j, rel); BStr(&j, ",\"environment\":"); JsonEsc(&j, der);
        BStr(&j, ",\"user\":{\"id\":"); JsonEsc(&j, id); BStr(&j, "}");
        BStr(&j, ",\"tags\":{\"tur\":"); JsonEsc(&j, tur); BStr(&j, ",\"surec\":"); JsonEsc(&j, sur); BStr(&j, ",\"dil\":"); JsonEsc(&j, dil);
        BStr(&j, ",\"windows\":"); JsonEsc(&j, win); BStr(&j, ",\"ekran_karti\":"); JsonEsc(&j, gpu); BStr(&j, ",\"yer\":"); JsonEsc(&j, yer); BStr(&j, ",\"ilk_adres\":"); JsonEsc(&j, ilk); BStr(&j, "}");
        BStr(&j, ",\"fingerprint\":["); JsonEsc(&j, tur); BStr(&j, ","); JsonEsc(&j, ver); BStr(&j, ","); JsonEsc(&j, ilk[0] ? ilk : yer); BStr(&j, "]");
        BStr(&j, ",\"extra\":{\"rapor\":"); JsonEsc(&j, txt); BStr(&j, "}}");
        if (j.p) BField(&b, bnd, "sentry", j.p);
        free(j.p);
        BStr(&b, "--"); BStr(&b, bnd); BStr(&b, "\r\nContent-Disposition: form-data; name=\"upload_file_minidump\"; filename=\"rapor.dmp\"\r\nContent-Type: application/octet-stream\r\n\r\n");
        BAdd(&b, dmp, dl); BStr(&b, "\r\n--"); BStr(&b, bnd); BStr(&b, "--\r\n");
        wchar_t path[300], hd[200]; wsprintfW(path, L"/api/%s/minidump/?sentry_key=%s", proj, key);
        wchar_t wb[40]; MultiByteToWideChar(CP_UTF8, 0, bnd, -1, wb, 40);
        wsprintfW(hd, L"Content-Type: multipart/form-data; boundary=%s\r\n", wb);
        if (b.p) code = HttpPost(host, path, hd, b.p, (DWORD)b.n);
    } else {      // programın gösterdiği hata: olay (envelope) uç noktası
        GUID g; CoCreateGuid(&g); char eid[40];
        snprintf(eid, sizeof eid, "%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x", g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
        const char *det = strstr(txt, "\n---"); det = det ? det + 5 : "";
        char ts[32]; { FILETIME ft; GetSystemTimeAsFileTime(&ft); unsigned long long u = (((unsigned long long)ft.dwHighDateTime << 32) | ft.dwLowDateTime) / 10000000ULL - 11644473600ULL; snprintf(ts, sizeof ts, "%llu", u); }
        BStr(&b, "{\"event_id\":\""); BStr(&b, eid); BStr(&b, "\"}\n{\"type\":\"event\"}\n");
        BStr(&b, "{\"event_id\":\""); BStr(&b, eid); BStr(&b, "\",\"timestamp\":"); BStr(&b, ts);
        BStr(&b, ",\"platform\":\"native\",\"level\":\"error\",\"logger\":\"videodownloader\",\"release\":"); JsonEsc(&b, rel);
        BStr(&b, ",\"environment\":"); JsonEsc(&b, der);
        BStr(&b, ",\"message\":{\"formatted\":"); JsonEsc(&b, msg); BStr(&b, "}");
        BStr(&b, ",\"user\":{\"id\":"); JsonEsc(&b, id); BStr(&b, "}");
        BStr(&b, ",\"tags\":{\"tur\":"); JsonEsc(&b, tur); BStr(&b, ",\"surec\":"); JsonEsc(&b, sur); BStr(&b, ",\"dil\":"); JsonEsc(&b, dil);
        BStr(&b, ",\"windows\":"); JsonEsc(&b, win); BStr(&b, ",\"ekran_karti\":"); JsonEsc(&b, gpu); BStr(&b, "}");
        BStr(&b, ",\"contexts\":{\"os\":{\"name\":\"Windows\",\"version\":"); JsonEsc(&b, win); BStr(&b, "},\"gpu\":{\"name\":"); JsonEsc(&b, gpu); BStr(&b, "}}");
        BStr(&b, ",\"extra\":{\"ayrinti\":"); JsonEsc(&b, det); BStr(&b, ",\"rapor\":"); JsonEsc(&b, txt); BStr(&b, "}}\n");
        wchar_t path[300], hd[100]; wsprintfW(path, L"/api/%s/envelope/?sentry_key=%s&sentry_version=7&sentry_client=videodownloader%%2F%s", proj, key, APP_VERSION);
        lstrcpyW(hd, L"Content-Type: application/x-sentry-envelope\r\n");   // anahtar adreste (?sentry_key=); ayrıca başlıkta verilirse Sentry 401 döner
        if (b.p) code = HttpPost(host, path, hd, b.p, (DWORD)b.n);
    }
    free(b.p); free(txt); free(dmp);
#ifdef VD_TEST
    { char t[96]; snprintf(t, sizeof t, "HATA gonderim HTTP %d", code); TestLog(t); }
#endif
    if (code >= 200 && code < 300) { DeleteFileW(tp); DeleteFileW(dp); return TRUE; }
    return FALSE;
}
static void Discard(const wchar_t *base) {
    wchar_t p[MAX_PATH + 8]; wsprintfW(p, L"%s.txt", base); DeleteFileW(p); wsprintfW(p, L"%s.dmp", base); DeleteFileW(p);
}
static DWORD WINAPI SendThread(LPVOID p) { wchar_t *b = (wchar_t *)p; SendReport(b); free(b); return 0; }
static void SendAsync(const wchar_t *base) {
    wchar_t *c = _wcsdup(base); HANDLE t = c ? CreateThread(NULL, 0, SendThread, c, 0, NULL) : NULL;
    if (t) CloseHandle(t); else free(c);
}

// ---------- kullanıcıya sorma ----------
// tur: 0 çökme, 1 donma, 2 hata, 3 önceki oturumdan kalanlar. Dönüş: TRUE = gönder
static BOOL Ask(int tur, const wchar_t *details) {
    int ayar = GetSettingInt(L"HataRaporu", 0);
    if (ayar == 1) return TRUE;
    if (ayar == 2) return FALSE;
    const wchar_t *title = tur == 0 ? TR(L"VideoDownloader beklenmedik şekilde kapandı.")
                         : tur == 1 ? TR(L"VideoDownloader bir süre yanıt vermedi.")
                         : tur == 2 ? TR(L"Bu hatayı geliştiriciye bildirelim mi?")
                         : TR(L"Önceki oturumda bildirilmemiş hatalar var.");
    const wchar_t *body = TR(L"Sorunu düzeltebilmemiz için geliştiriciye teknik bir rapor gönderilsin mi?\n\nRaporda program sürümü, Windows ve ekran kartı bilgisi ile hata anındaki program durumu bulunur; dosya adları ve video bağlantıları da yer alabilir. Videoların ve kişisel dosyaların gönderilmez.");
    TASKDIALOG_BUTTON bt[2] = { { 101, TR(L"Gönder") }, { 102, TR(L"Gönderme") } };
    TASKDIALOGCONFIG c; memset(&c, 0, sizeof c);
    c.cbSize = sizeof c; c.hwndParent = (tur != 0 && g_hwnd && IsWindowVisible(g_hwnd)) ? g_hwnd : NULL; c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | TDF_SIZE_TO_CONTENT;
    c.pszWindowTitle = APP_NAME; c.pszMainIcon = tur == 2 ? TD_INFORMATION_ICON : TD_WARNING_ICON;
    c.pszMainInstruction = title; c.pszContent = body;
    c.cButtons = 2; c.pButtons = bt; c.nDefaultButton = 101;
    c.pszVerificationText = TR(L"Bu soruyu bir daha sorma (seçimim hatırlansın)");
    c.pszExpandedInformation = details; c.pszExpandedControlText = TR(L"Raporu gizle"); c.pszCollapsedControlText = TR(L"Raporda ne var?");
    int btn = 0; BOOL ver = FALSE;
    if (FAILED(TaskDialogIndirect(&c, &btn, NULL, &ver))) {
        wchar_t m[1400]; _snwprintf(m, 1399, L"%s\n\n%s", title, body); m[1399] = 0;
        btn = MessageBoxW(c.hwndParent, m, APP_NAME, MB_YESNO | MB_ICONWARNING) == IDYES ? 101 : 102;
    }
    if (ver) SaveSettingInt(L"HataRaporu", btn == 101 ? 1 : 2);
    return btn == 101;
}
static void Details(const wchar_t *base, wchar_t *out, int cap) {   // rapor metni (gösterim için)
    out[0] = 0; wchar_t p[MAX_PATH + 8]; wsprintfW(p, L"%s.txt", base);
    DWORD n = 0; char *t = ReadAll(p, &n, 1 << 20); if (!t) return;
    if ((int)n > cap * 2 / 3) { int i = cap * 2 / 3; while (i > 0 && ((unsigned char)t[i] & 0xC0) == 0x80) i--; t[i] = 0; }   // çok uzunsa kes (UTF-8 harf sınırında)
    int w = MultiByteToWideChar(CP_UTF8, 0, t, -1, out, cap); if (w <= 0) out[0] = 0; out[cap - 1] = 0; free(t);
    wsprintfW(p, L"%s.dmp", base);
    if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES && (int)wcslen(out) + 80 < cap) wcscat(out, TR(L"\n+ hata anındaki program belleğinin küçük bir kesiti (minidump)"));
}
static void AskAndSend(const wchar_t *base, int tur) {
    DsnLoad();
    if (!H_dsn[0]) return;   // gönderilecek yer tanımlı değil: rapor yalnızca bilgisayarda kalır
    wchar_t *d = (wchar_t *)malloc(8192 * sizeof(wchar_t)); if (d) Details(base, d, 8192);
    BOOL ok = Ask(tur, d);
    free(d);
    if (ok) SendAsync(base); else Discard(base);
}
// donma bittiğinde (ana pencere mesajı)
void HataOnMsg(WPARAM w, LPARAM l) {
    if (w == 1 && l) { wchar_t base[MAX_PATH]; lstrcpynW(base, (const wchar_t *)l, MAX_PATH); AskAndSend(base, 1); }
}

// --hata <rapor>: çöken programın başlattığı küçük süreç
int HataRaporuMain(const wchar_t *base) {
    DsnLoad();
    if (!H_dsn[0] || GetSettingInt(L"HataRaporu", 0) == 2) return 0;
    wchar_t *d = (wchar_t *)malloc(8192 * sizeof(wchar_t)); if (d) Details(base, d, 8192);
    BOOL ok = Ask(0, d);
    free(d);
    if (ok) SendReport(base); else Discard(base);
    return 0;
}

// açılıştan sonra: gönderilmemiş eski raporlar (program kapatılırken donmuştu, internet yoktu vb.)
static DWORD WINAPI PendingThread(LPVOID p) {
    (void)p;
    Sleep(40000);
    DsnLoad();
    wchar_t pat[MAX_PATH + 8]; wsprintfW(pat, L"%s\\*.txt", H_dir);
    wchar_t list[20][MAX_PATH]; int n = 0;
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            FILETIME now; GetSystemTimeAsFileTime(&now);
            ULONGLONG age = ((((ULONGLONG)now.dwHighDateTime << 32) | now.dwLowDateTime) - (((ULONGLONG)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime)) / 10000000ULL;
            wchar_t b[MAX_PATH]; wsprintfW(b, L"%s\\%s", H_dir, fd.cFileName); b[wcslen(b) - 4] = 0;
            if (age > 30ULL * 86400 || n >= 20) Discard(b);   // 30 günden eski ya da çok fazla: sil
            else if (age > 120) lstrcpynW(list[n++], b, MAX_PATH);   // yeni yazılanlara dokunma (başka süreç işliyor olabilir)
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!n || !H_dsn[0]) return 0;
    int ayar = GetSettingInt(L"HataRaporu", 0);
    if (ayar == 2) { for (int i = 0; i < n; i++) Discard(list[i]); return 0; }
    if (ayar == 0) PostMessageW(g_hwnd, WM_APP_HATA, 2, (LPARAM)n);   // soru ana pencerede sorulur
    else for (int i = 0; i < n; i++) SendReport(list[i]);
    return 0;
}
void HataBekleyenler(void) { HANDLE t = CreateThread(NULL, 0, PendingThread, NULL, 0, NULL); if (t) CloseHandle(t); }
static DWORD WINAPI SendAllThread(LPVOID p) {
    BOOL send = (BOOL)(INT_PTR)p;
    wchar_t pat[MAX_PATH + 8]; wsprintfW(pat, L"%s\\*.txt", H_dir);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); if (h == INVALID_HANDLE_VALUE) return 0;
    wchar_t list[20][MAX_PATH]; int n = 0;
    do { if (n < 20) { wsprintfW(list[n], L"%s\\%s", H_dir, fd.cFileName); list[n][wcslen(list[n]) - 4] = 0; n++; } } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (int i = 0; i < n; i++) { if (send) SendReport(list[i]); else Discard(list[i]); }
    return 0;
}
void HataOnPending(int n) {
    wchar_t d[300]; wsprintfW(d, TR(L"Gönderilmemiş rapor sayısı: %d"), n);
    BOOL ok = Ask(3, d);
    HANDLE t = CreateThread(NULL, 0, SendAllThread, (LPVOID)(INT_PTR)ok, 0, NULL); if (t) CloseHandle(t);
}

// Seçenekler menüsü
void HataMenu(HMENU m, int idBase) {
    int a = GetSettingInt(L"HataRaporu", 0);
    HMENU u = CreatePopupMenu();
    AppendMenuW(u, MF_STRING | (a == 0 ? MF_CHECKED : 0), idBase + 0, TR(L"Göndermeden önce sor"));
    AppendMenuW(u, MF_STRING | (a == 1 ? MF_CHECKED : 0), idBase + 1, TR(L"Sormadan gönder"));
    AppendMenuW(u, MF_STRING | (a == 2 ? MF_CHECKED : 0), idBase + 2, TR(L"Gönderme"));
    AppendMenuW(u, MF_SEPARATOR, 0, NULL);
    AppendMenuW(u, MF_STRING, idBase + 3, TR(L"Hata raporları klasörünü aç"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)u, TR(L"Hata raporları"));
}
BOOL HataMenuSec(int c, int idBase) {
    if (c >= idBase && c <= idBase + 2) { SaveSettingInt(L"HataRaporu", c - idBase); return TRUE; }
    if (c == idBase + 3) { SHCreateDirectoryExW(NULL, H_dir, NULL); wchar_t a[MAX_PATH + 4]; wsprintfW(a, L"\"%s\"", H_dir); ExplorerOpen(a); return TRUE; }
    return FALSE;
}
// ---------- Windows Akıllı Uygulama Denetimi (Smart App Control) ----------
// İmzasız araçları (yt-dlp'nin modülleri, ffmpeg, libmpv DLL'leri) engelleyebilir. Windows bunu "Bozuk Görüntü"
// (0xC0E90002) ya da ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION (4551) olarak bildirir; dosyalar bozuk değildir.
static volatile LONG H_sacShown = 0;
BOOL SacEngel(DWORD hata, DWORD cikis) { return hata == 4551 || cikis == 0xC0E90002u; }
void SacGoster(void) {
    if (InterlockedExchange(&H_sacShown, 1)) return;   // oturumda bir kez
    if (Msg(NULL, TR(L"Windows'un \"Akıllı Uygulama Denetimi\" özelliği, programın kullandığı açık kaynak araçlardan birini engelledi. Dosyalar bozuk değil: bu araçlar dijital imzalı olmadığı için Windows onları tanımıyor. Bu yüzden indirme, oynatma ya da kayıt çalışmayabilir.\n\nDüzeltmek için: Windows Güvenliği > Uygulama ve tarayıcı denetimi > Akıllı Uygulama Denetimi ayarları > Kapalı.\n\nBu ayarı şimdi açayım mı?"), MB_YESNO | MB_ICONWARNING) == IDYES)
        ShellExecuteW(NULL, L"open", L"windowsdefender://smartapp/", NULL, NULL, SW_SHOWNORMAL);
}
void SacKontrol(DWORD hata, DWORD cikis) {
    if (!SacEngel(hata, cikis) || H_sacShown) return;
    if (g_hwnd && GetWindowThreadProcessId(g_hwnd, NULL) != GetCurrentThreadId()) PostMessageW(g_hwnd, WM_APP_HATA, 3, 0);
    else SacGoster();
}

#ifdef VD_TEST
void HataTestCokme(void) { volatile int *p = NULL; *p = 1; }
void HataTestGonder(void) {   // test: programın gösterdiği bir hata gibi rapor oluştur
    HataBildir(L"Test hatası (VD_TEST)", L"Bu bir deneme raporudur.\r\nİkinci satır: çğıöşü ÇĞİÖŞÜ");
}
const wchar_t *HataKlasor(void) { return H_dir; }
void HataTestDsn(const wchar_t *d) { if (!lstrcmpW(d, L"-")) d = L""; lstrcpynW(H_dsn, d[0] ? d : SENTRY_DSN, 300); WritePrivateProfileStringW(L"Ayarlar", L"TestDsn", d[0] ? d : NULL, g_ini); }
void HataTestListe(void) {   // klasördeki raporları test günlüğüne yaz
    wchar_t pat[MAX_PATH + 8]; wsprintfW(pat, L"%s\\*", H_dir);
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW(pat, &fd); int n = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do { if (fd.cFileName[0] == L'.') continue; char b[400], nm[300]; WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, nm, 300, NULL, NULL);
             snprintf(b, sizeof b, "HATA dosya %s %lu", nm, fd.nFileSizeLow); TestLog(b); n++; } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    char b[64]; snprintf(b, 64, "HATA dosya sayisi %d, ayar %d", n, GetSettingInt(L"HataRaporu", 0)); TestLog(b);
}
void HataTestBekleyen(void) { HataOnPending(1); }
#endif
