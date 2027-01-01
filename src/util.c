// VideoDownloader - yardımcılar, çizim, düğmeler, isim sorma penceresi
#include "common.h"
#include <shobjidl.h>

int VdDrawText(HDC dc, LPCWSTR s, int n, LPRECT r, UINT f) {
    if (LangIsRtl() && s) {
        int len = n < 0 ? lstrlenW(s) : n;
        for (int i = 0; i < len; i++) if (s[i] >= 0x0600 && s[i] <= 0x06FF) { f |= DT_RTLREADING; break; }
    }
    return (DrawTextW)(dc, s, n, r, f);
}
#include "ui.h"
#include <commctrl.h>

char *ReadTextFile(const wchar_t *path, DWORD limit) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size;
    char *buf = NULL;
    if (GetFileSizeEx(f, &size) && size.QuadPart >= 0 && size.QuadPart <= limit) {
        DWORD n = (DWORD)size.QuadPart, rd = 0;
        buf = malloc((size_t)n + 1);
        if (buf && ReadFile(f, buf, n, &rd, NULL) && rd == n && !memchr(buf, 0, n)) buf[n] = 0;
        else { free(buf); buf = NULL; }
    }
    CloseHandle(f);
    return buf;
}

BOOL WriteBytes(HANDLE f, const void *data, DWORD size) {
    DWORD wr;
    return WriteFile(f, data, size, &wr, NULL) && wr == size;
}

BOOL CommitFile(HANDLE f, const wchar_t *tmp, const wchar_t *path, BOOL ok) {
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    if (ok) ok = FlushFileBuffers(f);
    if (!CloseHandle(f)) ok = FALSE;
    if (ok) ok = MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) DeleteFileW(tmp);
    return ok;
}

BOOL FileExists(const wchar_t *p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
BOOL DirExists(const wchar_t *p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
void PathJoin(wchar_t *out, const wchar_t *a, const wchar_t *b) {
    wchar_t tmp[MAX_PATH];
    lstrcpynW(tmp, a, MAX_PATH);
    size_t n = wcslen(tmp);
    if (n && tmp[n - 1] != L'\\' && n < MAX_PATH - 1) { tmp[n] = L'\\'; tmp[n + 1] = 0; }
    wcsncat(tmp, b, MAX_PATH - wcslen(tmp) - 1);
    lstrcpynW(out, tmp, MAX_PATH);
}
int Msg(HWND owner, const wchar_t *text, UINT flags) { return MessageBoxW(owner ? owner : g_hwnd, text, APP_NAME, flags); }
char *ToUtf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *b = n ? malloc(n) : NULL;
    if (!b || !WideCharToMultiByte(CP_UTF8, 0, w, -1, b, n, NULL, NULL)) { free(b); return NULL; }
    return b;
}
wchar_t *FromUtf8(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = n ? malloc(sizeof(wchar_t) * n) : NULL;
    if (!w || !MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n)) { free(w); return NULL; }
    return w;
}
// Arka plan işleri (küçük resim, güncelleme) kendi iş parçacığında VdBackgroundThread() çağırır: o iş parçacığının
// başlattığı yardımcı programlar düşük öncelikle çalışır, böylece oyun/izleme sırasında bilgisayarı yavaşlatmaz.
static _Thread_local DWORD t_childPrio = 0;
void VdBackgroundThread(DWORD childPrio) {
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);   // disk ve bellek önceliği de düşer
    t_childPrio = childPrio;
}
// Restrict inheritance to this child's standard handles. In particular an
// unrelated encoder must never keep another worker's pipe open after EOF.
BOOL StartPiped(wchar_t *cmd, DWORD flags, const wchar_t *cwd, const STARTUPINFOW *si, PROCESS_INFORMATION *pi) {
    STARTUPINFOEXW ex = {0};
    ex.StartupInfo = *si;
    ex.StartupInfo.cb = sizeof(ex);
    HANDLE handles[3], nullDevice = NULL;
    HANDLE *streams[] = { &ex.StartupInfo.hStdInput, &ex.StartupInfo.hStdOutput, &ex.StartupInfo.hStdError };
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    int count = 0;
    for (int i = 0; i < 3; ++i) {
        HANDLE h = *streams[i];
        if (!h || h == INVALID_HANDLE_VALUE) {
            if (!nullDevice) nullDevice = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
            if (nullDevice == INVALID_HANDLE_VALUE) return FALSE;
            *streams[i] = h = nullDevice;
        }
        int j = 0;
        while (j < count && handles[j] != h) ++j;
        if (j == count) handles[count++] = h;
    }
    SIZE_T bytes = 0;
    InitializeProcThreadAttributeList(NULL, 1, 0, &bytes);
    ex.lpAttributeList = bytes ? malloc(bytes) : NULL;
    BOOL ready = ex.lpAttributeList && InitializeProcThreadAttributeList(ex.lpAttributeList, 1, 0, &bytes);
    BOOL ok = ready && UpdateProcThreadAttribute(ex.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
        handles, count * sizeof(HANDLE), NULL, NULL) &&
        CreateProcessW(NULL, cmd, NULL, NULL, TRUE, flags | EXTENDED_STARTUPINFO_PRESENT, NULL, cwd, &ex.StartupInfo, pi);
    DWORD err = ex.lpAttributeList ? GetLastError() : ERROR_NOT_ENOUGH_MEMORY;
    if (ready) DeleteProcThreadAttributeList(ex.lpAttributeList);
    free(ex.lpAttributeList);
    if (nullDevice) CloseHandle(nullDevice);
    if (!ok) SetLastError(err);
    return ok;
}

// The worker owns the handle. Unpublish it under the same lock used by
// cancellation, before closing it, so a reused handle cannot be targeted.
static SRWLOCK taskLock = SRWLOCK_INIT;
static void TerminateTask(HANDLE h, BOOL job) {
    if (job) TerminateJobObject(h, 1);
    else TerminateProcess(h, 1);
}
void TrackTask(HANDLE *slot, HANDLE handle, volatile LONG *stop, BOOL job) {
    AcquireSRWLockExclusive(&taskLock);
    *slot = handle;
    if (*stop) TerminateTask(handle, job);
    ReleaseSRWLockExclusive(&taskLock);
}
void StopTask(HANDLE *slot, volatile LONG *stop, BOOL job) {
    AcquireSRWLockExclusive(&taskLock);
    InterlockedExchange(stop, 1);
    if (*slot) TerminateTask(*slot, job);
    ReleaseSRWLockExclusive(&taskLock);
}
void ReleaseTask(HANDLE *slot) {
    AcquireSRWLockExclusive(&taskLock);
    *slot = NULL;
    ReleaseSRWLockExclusive(&taskLock);
}

BOOL StartTask(const wchar_t *cmd, const wchar_t *cwd, DWORD priority, HANDLE *readEnd,
               HANDLE *job, PROCESS_INFORMATION *pi, HANDLE *slot, volatile LONG *stop) {
    if (*stop) return FALSE;
    SECURITY_ATTRIBUTES sa = {sizeof(sa), NULL, TRUE};
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return FALSE;
    STARTUPINFOW si = {sizeof(si)};
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = wr;
    HANDLE group = CreateJobObjectW(NULL, NULL);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = {0};
    li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    wchar_t *copy = _wcsdup(cmd);
    BOOL ok = copy && group && SetInformationJobObject(group, JobObjectExtendedLimitInformation, &li, sizeof(li)) &&
        StartPiped(copy, CREATE_NO_WINDOW | priority | CREATE_SUSPENDED, cwd, &si, pi);
    free(copy);
    CloseHandle(wr);
    if (ok) {
        ok = AssignProcessToJobObject(group, pi->hProcess) && !*stop && ResumeThread(pi->hThread) != (DWORD)-1;
        CloseHandle(pi->hThread);
        if (!ok) {
            TerminateProcess(pi->hProcess, 1);
            CloseHandle(pi->hProcess);
        }
    }
    if (!ok) {
        if (group) CloseHandle(group);
        CloseHandle(rd);
        return FALSE;
    }
    *readEnd = rd;
    *job = group;
    TrackTask(slot, group, stop, TRUE);
    return TRUE;
}

DWORD RunHidden(wchar_t *cmd, const wchar_t *cwd, DWORD timeoutMs) {
    STARTUPINFOW si = { sizeof(si) };
    PROCESS_INFORMATION pi;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | t_childPrio, NULL, cwd, &si, &pi)) { SacKontrol(GetLastError(), 0); return (DWORD)-1; }
    DWORD code = (DWORD)-2;
    if (WaitForSingleObject(pi.hProcess, timeoutMs) == WAIT_OBJECT_0) { GetExitCodeProcess(pi.hProcess, &code); SacKontrol(0, code); }
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return code;
}
// Veri okuyan çağrılara yalnız başarılı stdout, tanılama için stderr de döndürülür.
static char *CaptureOutput(wchar_t *cmd, const wchar_t *cwd, DWORD timeoutMs, BOOL diagnostics) {
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    HANDLE rd, wr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return NULL;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdOutput = wr; si.hStdError = diagnostics ? wr : NULL; si.hStdInput = NULL;
    PROCESS_INFORMATION pi;
    if (!StartPiped(cmd, CREATE_NO_WINDOW | t_childPrio, cwd, &si, &pi)) { SacKontrol(GetLastError(), 0); CloseHandle(rd); CloseHandle(wr); return NULL; }
    CloseHandle(wr);
    size_t cap = 4096, len = 0;
    char *buf = (char *)malloc(cap);
    ULONGLONG start = GetTickCount64();
    BOOL done = FALSE, complete = FALSE;
    while (buf && GetTickCount64() - start < timeoutMs) {
        DWORD available = 0, got;
        if (!PeekNamedPipe(rd, NULL, 0, NULL, &available, NULL)) {
            if (GetLastError() != ERROR_BROKEN_PIPE) break;
            available = 0;
        }
        if (!available) {
            if (done) { complete = TRUE; break; }
            DWORD state = WaitForSingleObject(pi.hProcess, 15);
            if (state == WAIT_FAILED) break;
            done = state == WAIT_OBJECT_0;
            continue;
        }
        if (len + 1 == cap) {
            if (cap >= 32 * 1024 * 1024) break;
            char *grown = realloc(buf, cap * 2);
            if (!grown) break;
            buf = grown; cap *= 2;
        }
        DWORD room = (DWORD)(cap - len - 1);
        if (!ReadFile(rd, buf + len, available < room ? available : room, &got, NULL) || !got) break;
        len += got;
    }
    if (!complete) {
        if (!done) TerminateProcess(pi.hProcess, 1);
        free(buf); buf = NULL;
    } else {
        DWORD ec = 1;
        if (!GetExitCodeProcess(pi.hProcess, &ec) || ec != 0) {
            SacKontrol(0, ec);
            if (!diagnostics) { free(buf); buf = NULL; }
        }
        if (buf) buf[len] = 0;
    }
    CloseHandle(rd); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return buf;
}
char *RunCapture(wchar_t *cmd, const wchar_t *cwd, DWORD timeoutMs) {
    return CaptureOutput(cmd, cwd, timeoutMs, FALSE);
}
char *RunDiagnostics(wchar_t *cmd, const wchar_t *cwd, DWORD timeoutMs) {
    return CaptureOutput(cmd, cwd, timeoutMs, TRUE);
}
BOOL Online(void) {
    static BOOL inited = FALSE;
    if (!inited) { WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); inited = TRUE; }
    struct addrinfo hints, *res = NULL, *ai;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo("www.youtube.com", "443", &hints, &res) != 0 || !res) return FALSE;
    BOOL ok = FALSE;
    for (ai = res; ai && !ok; ai = ai->ai_next) {
        SOCKET s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        u_long nb = 1; ioctlsocket(s, FIONBIO, &nb);
        connect(s, ai->ai_addr, (int)ai->ai_addrlen);
        fd_set wf, ef; FD_ZERO(&wf); FD_ZERO(&ef); FD_SET(s, &wf); FD_SET(s, &ef);
        struct timeval tv = { 3, 0 };
        if (select(0, NULL, &wf, &ef, &tv) > 0 && FD_ISSET(s, &wf)) {
            int err = 0, len = sizeof(err);
            getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &len);
            ok = (err == 0);
        }
        closesocket(s);
    }
    freeaddrinfo(res);
    return ok;
}

// ---------- çizim ----------
void FillRound(HDC dc, RECT *r, COLORREF c, int rad) {
    HBRUSH b = CreateSolidBrush(c); HPEN p = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ ob = SelectObject(dc, b), op = SelectObject(dc, p);
    RoundRect(dc, r->left, r->top, r->right, r->bottom, rad, rad);
    SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(b); DeleteObject(p);
}
void FillRectC(HDC dc, RECT *r, COLORREF c) { HBRUSH b = CreateSolidBrush(c); FillRect(dc, r, b); DeleteObject(b); }
void TextAt(HDC dc, int x, int y, const wchar_t *t, HFONT f, COLORREF c) {
    SelectObject(dc, f); SetTextColor(dc, c); SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, x, y, t, (int)wcslen(t));
}
void DrawLogo(HDC dc, int x, int y, int sz) {
    RECT r = { x, y, x + sz, y + sz };
    FillRound(dc, &r, C_GREEN, sz / 3);
    HBRUSH wb = CreateSolidBrush(C_WHITE); HPEN wp = CreatePen(PS_SOLID, 1, C_WHITE);
    HGDIOBJ ob = SelectObject(dc, wb), op = SelectObject(dc, wp);
    int cx = x + sz / 2;
    Rectangle(dc, cx - sz / 10, y + sz * 2 / 10, cx + sz / 10, y + sz * 5 / 10);
    POINT tri[3] = { { x + sz * 25 / 100, y + sz * 48 / 100 }, { x + sz * 75 / 100, y + sz * 48 / 100 }, { cx, y + sz * 72 / 100 } };
    Polygon(dc, tri, 3);
    Rectangle(dc, x + sz * 22 / 100, y + sz * 78 / 100, x + sz * 78 / 100, y + sz * 85 / 100);
    SelectObject(dc, ob); SelectObject(dc, op); DeleteObject(wb); DeleteObject(wp);
}
void FmtTime(double t, wchar_t *out) {
    if (!(t >= 0) || t > 1e8) t = 0;
    int s = (int)(t + 0.5), h = s / 3600, m = (s / 60) % 60; s %= 60;
    if (h) wsprintfW(out, L"%d:%02d:%02d", h, m, s); else wsprintfW(out, L"%d:%02d", m, s);
}
void FmtSize(ULONGLONG b, wchar_t *out) {
    double v = (double)b; const wchar_t *u = L"B";
    if (v >= 1024.0 * 1024 * 1024) { v /= 1024.0 * 1024 * 1024; u = L"GB"; }
    else if (v >= 1024.0 * 1024) { v /= 1024.0 * 1024; u = L"MB"; }
    else if (v >= 1024) { v /= 1024; u = L"KB"; }
    int whole = (int)v, frac = (int)((v - whole) * 10 + 0.5);
    if (frac >= 10) { whole++; frac = 0; }
    if (u[0] == L'B' || whole >= 100) wsprintfW(out, L"%d %s", whole, u);
    else wsprintfW(out, L"%d%c%d %s", whole, LangDec(), frac, u);
}

// ---------- düğmeler ----------
// ---------- düğmeler ----------
// Fareyle üzerine gelme (hover) takibi: her düğme alt sınıflanır
static WNDPROC g_btnOld = NULL;
static LRESULT CALLBACK BtnProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_MOUSEMOVE && !GetPropW(h, L"vdhov")) {
        SetPropW(h, L"vdhov", (HANDLE)1);
        TRACKMOUSEEVENT t = { sizeof(t), TME_LEAVE, h, 0 }; TrackMouseEvent(&t);
        InvalidateRect(h, NULL, FALSE);
    } else if (m == WM_MOUSELEAVE) { RemovePropW(h, L"vdhov"); InvalidateRect(h, NULL, FALSE); }
    else if (m == WM_SETCURSOR && IsWindowEnabled(h)) { SetCursor(LoadCursor(NULL, IDC_HAND)); return TRUE; }
    else if (m == WM_NCDESTROY) RemovePropW(h, L"vdhov");
    return CallWindowProcW(g_btnOld, h, m, w, l);
}
HWND Btn(HWND p, const wchar_t *t, int id, int x, int y, int w, int h) {
    HWND b = CreateWindowW(L"BUTTON", t, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, S(x), S(y), S(w), S(h), p, (HMENU)(INT_PTR)id, NULL, NULL);
    WNDPROC o = (WNDPROC)SetWindowLongPtrW(b, GWLP_WNDPROC, (LONG_PTR)BtnProc);
    if (!g_btnOld) g_btnOld = o;
    return b;
}
void BtnStyle(HWND b, int style, BOOL panelParent) {
    LONG_PTR v = GetWindowLongPtrW(b, GWLP_USERDATA);
    v = (v & BSF_ON) | style | (panelParent ? BSF_PANEL : 0);
    SetWindowLongPtrW(b, GWLP_USERDATA, v);
}
void BtnOn(HWND b, BOOL on) {
    LONG_PTR v = GetWindowLongPtrW(b, GWLP_USERDATA);
    LONG_PTR nv = on ? (v | BSF_ON) : (v & ~BSF_ON);
    if (nv != v) { SetWindowLongPtrW(b, GWLP_USERDATA, nv); InvalidateRect(b, NULL, FALSE); }
}
void DrawGlyph(HDC dc, RECT *r, wchar_t glyph, COLORREF c, HFONT f) {
    wchar_t s[2] = { glyph, 0 };
    SelectObject(dc, f ? f : g_fIcon); SetTextColor(dc, c); SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, s, 1, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}
static BOOL IsPUA(wchar_t c) { return c >= 0xE000 && c <= 0xF8FF; }
// "DURAKLAT" -> "Duraklat": tamamı büyük harf yazılmış etiketleri cümle düzenine çevirir (Türkçe kurallarıyla)
static void SentenceCase(wchar_t *t) {
    int up = 0, low = 0;
    for (wchar_t *c = t; *c; c++) { if (IsCharUpperW(*c)) up++; else if (IsCharLowerW(*c)) low++; }
    if (low || up < 2) return;
    wchar_t w[128]; int n = (int)wcslen(t); if (n > 127) return;
    LCMapStringEx(LangLocale(), LCMAP_LOWERCASE | LCMAP_LINGUISTIC_CASING, t, n + 1, w, 128, NULL, NULL, 0);
    // rakam içeren ya da kısaltma olan kelimeler (MP4, 4K, FPS, PNG) aynen kalsın
    static const wchar_t *keep[] = { L"FPS", L"PNG", L"MP3", L"MP4", L"HD", L"SUB", NULL };
    int i = 0;
    while (t[i]) {
        while (t[i] && !IsCharAlphaNumericW(t[i])) i++;
        int s0 = i; BOOL digit = FALSE;
        while (t[i] && IsCharAlphaNumericW(t[i])) { if (t[i] >= L'0' && t[i] <= L'9') digit = TRUE; i++; }
        if (i == s0) break;
        BOOL k = digit;
        for (int q = 0; keep[q] && !k; q++) if ((int)wcslen(keep[q]) == i - s0 && !wcsncmp(t + s0, keep[q], i - s0)) k = TRUE;
        if (k) memcpy(w + s0, t + s0, (i - s0) * sizeof(wchar_t));
    }
    // ilk harf büyük
    for (int j = 0; w[j]; j++) if (IsCharAlphaW(w[j])) {
        if (w[j] == L'i') w[j] = 0x130; else if (w[j] == 0x131) w[j] = L'I'; else { wchar_t u[2] = { w[j], 0 }; CharUpperW(u); w[j] = u[0]; }
        break;
    }
    lstrcpyW(t, w);
}
static void ButtonParts(HWND b, wchar_t *icon, wchar_t *label, wchar_t *value, int cap) {
    // metin biçimleri:  "<simge>  Etiket"  ·  "Etiket:  Değer  ▾"
    wchar_t t[256]; GetWindowTextW(b, t, 256);
    *icon = 0; label[0] = value[0] = 0;
    wchar_t *p = t;
    if (IsPUA(*p)) { *icon = *p; p++; while (*p == L' ') p++; }
    // eski düz simgeler (⤓ ▶ ❚❚ ←) -> modern simge
    if (!*icon) {
        if (!wcsncmp(p, L"⤓", 1)) { *icon = 0xE896; p++; }
        else if (!wcsncmp(p, L"▶", 1)) { *icon = 0xE768; p++; }
        else if (!wcsncmp(p, L"❚❚", 2)) { *icon = 0xE769; p += 2; }
        else if (!wcsncmp(p, L"←", 1)) { *icon = 0xE72B; p++; }
        else if (!wcsncmp(p, L"■", 1)) { *icon = 0xE71A; p++; }
        else if (!wcsncmp(p, L"●", 1)) { *icon = 0xE7C8; p++; }
        while (*p == L' ') p++;
    }
    size_t n = wcslen(p);
    BOOL chev = FALSE;
    while (n && (p[n - 1] == L' ' || p[n - 1] == L'▾')) { if (p[n - 1] == L'▾') chev = TRUE; p[--n] = 0; }
    wchar_t *colon = chev ? wcspbrk(p, L":\xFF1A") : NULL;   // ASCII ya da tam genişlikli iki nokta (Çince/Japonca)
    if (colon) { *colon = 0; lstrcpynW(label, p, cap); wchar_t *v = colon + 1; while (*v == L' ') v++; lstrcpynW(value, v, cap); }
    else lstrcpynW(label, p, cap);
    if (chev && !colon) lstrcpynW(value, L"", cap);
    SentenceCase(label);
    if (chev) wcscat(value, L"\x01");   // açılır menü işareti
}
int BtnFitWidth(HWND b) {
    wchar_t ic, lab[128], val[128]; ButtonParts(b, &ic, lab, val, 128);
    HDC dc = GetDC(b); SIZE a = { 0 }, v = { 0 };
    LONG_PTR st = GetWindowLongPtrW(b, GWLP_USERDATA) & 0xFF;
    SelectObject(dc, (st == BST_GREEN || st == BST_TAB || st == BST_FILTER) ? g_fSemi : g_fNorm); GetTextExtentPoint32W(dc, lab, (int)wcslen(lab), &a);
    BOOL chev = val[0] && val[wcslen(val) - 1] == 1; if (chev) val[wcslen(val) - 1] = 0;
    SelectObject(dc, g_fSemi); if (val[0]) GetTextExtentPoint32W(dc, val, (int)wcslen(val), &v);
    ReleaseDC(b, dc);
    return a.cx + (val[0] ? v.cx + S(8) : 0) + (ic ? S(26) : 0) + (chev ? S(22) : 0) + S(26);
}
void DrawSwitch(HDC dc, RECT *r, BOOL on, BOOL disabled) {
    FillRound(dc, r, disabled ? RGB(70, 70, 70) : on ? C_GREEN : RGB(90, 90, 90), S(20));
    int x = on ? r->right - S(18) : r->left + S(2), cy = (r->top + r->bottom) / 2;
    RECT knob = { x, cy - S(8), x + S(16), cy + S(8) };
    FillRound(dc, &knob, disabled ? RGB(150, 150, 150) : RGB(245, 245, 245), S(16));
}
void DrawButton(DRAWITEMSTRUCT *d) {
    HWND hb = d->hwndItem;
    LONG_PTR v = GetWindowLongPtrW(hb, GWLP_USERDATA);
    int style = (int)(v & 0xFF);
    BOOL on = (v & BSF_ON) != 0, panel = (v & BSF_PANEL) != 0;
    BOOL dis = (d->itemState & ODS_DISABLED) != 0, down = (d->itemState & ODS_SELECTED) != 0;
    BOOL hov = GetPropW(hb, L"vdhov") != NULL && !dis;
    COLORREF pbg = panel ? C_PANEL : C_BG;
    // zemin rengi: düğmenin altındaki gerçek rengi bul (üst başlık çubuğu ayrı renkte)
    { RECT wr; GetWindowRect(hb, &wr); POINT pt = { wr.left, wr.top }; ScreenToClient(GetParent(hb), &pt);
      if (GetParent(hb) == g_hwnd && !(GetWindowLongPtrW(g_hwnd, GWL_STYLE) & WS_CHILD) && pt.y < S(60)) pbg = C_HEAD; }
    COLORREF bg = hov ? C_HOVER : C_PANEL2, fg = C_WHITE, vfg = C_WHITE, ic = C_WHITE;
    HFONT f = g_fNorm;
    UINT align = DT_CENTER;
    BOOL fill = TRUE, underline = FALSE;
    switch (style) {
    case BST_GRAY: if (on) { bg = hov ? C_HOVER : C_SELBG; ic = C_GREEN; } break;
    case BST_BIGGRAY: if (on) { bg = hov ? C_HOVER : C_SELBG; } f = g_fSemi; break;
    case BST_GREEN: bg = down ? C_GREEN_D : C_GREEN; f = g_fSemi; fg = RGB(8, 16, 20); ic = fg; break;
    case BST_RED: bg = on ? C_PANEL2 : (down ? C_RED_D : hov ? RGB(236, 92, 92) : C_RED); f = g_fSemi; break;
    case BST_WHITE: bg = hov ? RGB(255, 255, 255) : RGB(225, 225, 225); fg = ic = RGB(20, 20, 20); break;
    case BST_TAB: fill = FALSE; fg = ic = on ? C_WHITE : hov ? RGB(200, 200, 200) : C_GRAY; underline = on; f = on ? g_fSemi : g_fNorm; break;
    case BST_FILTER: fill = FALSE; fg = ic = on ? C_WHITE : hov ? RGB(200, 200, 200) : C_GRAY; underline = on; f = on ? g_fSemi : g_fNorm; break;
    case BST_DROP: fill = hov || down || on; bg = on ? (hov ? C_HOVER : C_PANEL2) : C_HOVER; align = DT_LEFT; fg = C_GRAY; vfg = C_WHITE; break;
    case BST_DANGER: if (hov) { bg = RGB(92, 44, 44); fg = ic = RGB(255, 140, 140); } break;
    }
    if (down && style != BST_GREEN && style != BST_RED) bg = C_PANEL;
    if (dis) { bg = C_DIS; fg = vfg = ic = RGB(110, 110, 110); }
    HDC dc = d->hDC;
    FillRectC(dc, &d->rcItem, pbg);
    if (fill) FillRound(dc, &d->rcItem, bg, S(6));
    wchar_t icon, lab[128], val[128]; ButtonParts(hb, &icon, lab, val, 128);
    BOOL chev = val[0] && val[wcslen(val) - 1] == 1; if (chev) val[wcslen(val) - 1] = 0;
    SetBkMode(dc, TRANSPARENT);
    RECT r = d->rcItem;
    if (style == BST_DROP && !val[0]) fg = dis ? fg : C_WHITE;
    // "Ayar: AÇIK/KAPALI" biçimindeki düğmeler anahtar (switch) olarak çizilir
    if ((style == BST_GRAY || style == BST_BIGGRAY) && !chev && !icon) {
        wchar_t *col = wcsrchr(lab, L':');
        if (col) {
            wchar_t *vv = col + 1; while (*vv == L' ') vv++;
            static const wchar_t *onW[] = { L"AÇIK", L"EVET", L"GÖSTER", NULL }, *offW[] = { L"KAPALI", L"HAYIR", L"GİZLE", NULL };
            int st = -1;
            for (int q = 0; onW[q]; q++) if (!lstrcmpW(vv, onW[q]) || !lstrcmpW(vv, TR(onW[q]))) st = 1;
            for (int q = 0; offW[q]; q++) if (!lstrcmpW(vv, offW[q]) || !lstrcmpW(vv, TR(offW[q]))) st = 0;
            if (st >= 0) {
                *col = 0;
                FillRectC(dc, &d->rcItem, pbg);
                FillRound(dc, &d->rcItem, hov ? C_HOVER : C_PANEL2, S(6));
                RECT lr = { r.left + S(14), r.top, r.right - S(64), r.bottom };
                SelectObject(dc, g_fNorm); SetTextColor(dc, dis ? RGB(110, 110, 110) : C_WHITE);
                DrawTextW(dc, lab, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                int cy = (r.top + r.bottom) / 2;
                RECT trk = { r.right - S(54), cy - S(10), r.right - S(14), cy + S(10) };
                DrawSwitch(dc, &trk, st, dis);
                return;
            }
        }
    }
    SIZE sl = { 0 }, sv = { 0 };
    SelectObject(dc, f); GetTextExtentPoint32W(dc, lab, (int)wcslen(lab), &sl);
    if (val[0]) { SelectObject(dc, g_fSemi); GetTextExtentPoint32W(dc, val, (int)wcslen(val), &sv); }
    int iw = icon ? S(16) + (lab[0] ? S(9) : 0) : 0;
    int total = iw + sl.cx + (val[0] ? S(6) + sv.cx : 0) + (chev ? S(18) : 0);
    int x = (align == DT_LEFT) ? r.left + S(12) : r.left + ((r.right - r.left) - total) / 2;
    if (x < r.left + S(6)) x = r.left + S(6);
    if (icon) { RECT ir = { x, r.top, x + S(16), r.bottom }; DrawGlyph(dc, &ir, icon, ic, g_fIcon); x += iw; }
    int right = r.right - S(8) - (chev ? S(18) : 0);
    if (lab[0]) {
        RECT lr = { x, r.top, right, r.bottom };
        SelectObject(dc, f); SetTextColor(dc, fg);
        DrawTextW(dc, lab, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        x += sl.cx + S(6);
    }
    if (val[0] && x < right) {
        RECT vr = { x, r.top, right, r.bottom };
        SelectObject(dc, g_fSemi); SetTextColor(dc, vfg);
        DrawTextW(dc, val, -1, &vr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        x += sv.cx;
    }
    if (chev) {
        int cx = (align == DT_LEFT || x + S(18) > r.right) ? r.right - S(22) : x + S(4);
        RECT cr = { cx, r.top + S(1), cx + S(16), r.bottom };
        SelectObject(dc, g_fTiny);
        DrawGlyph(dc, &cr, 0xE70D, dis ? RGB(110, 110, 110) : C_GRAY, g_fTiny == NULL ? g_fIcon : g_fIcon);
    }
    if (underline) {
        RECT u = d->rcItem; u.top = u.bottom - S(2);
        int tw = iw + sl.cx; int ux = d->rcItem.left + ((d->rcItem.right - d->rcItem.left) - tw) / 2;
        u.left = ux; u.right = ux + tw;
        FillRectC(dc, &u, C_GREEN);
    }
}

// ---------- isim sorma penceresi ----------
static wchar_t g_inBuf[MAX_PATH];
static int g_inResult = -1;
static HWND g_inEdit;
#define ID_IN_OK 9001
#define ID_IN_CANCEL 9002
static LRESULT CALLBACK InputProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_DRAWITEM: DrawButton((DRAWITEMSTRUCT *)l); return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); RECT cr; GetClientRect(h, &cr); FillRect(dc, &cr, g_brBg);
        if (g_inEdit) { RECT er; GetWindowRect(g_inEdit, &er); MapWindowPoints(NULL, h, (POINT *)&er, 2); InflateRect(&er, S(8), S(7)); FillRound(dc, &er, C_EDIT, S(6)); }
        EndPaint(h, &ps); return 0;
    }
    case WM_CTLCOLOREDIT: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_EDIT); return (LRESULT)g_brEdit;
    case WM_CTLCOLORSTATIC: SetTextColor((HDC)w, C_WHITE); SetBkColor((HDC)w, C_BG); return (LRESULT)g_brBg;
    case WM_COMMAND:
        if (LOWORD(w) == ID_IN_OK) { GetWindowTextW(g_inEdit, g_inBuf, MAX_PATH); g_inResult = 1; DestroyWindow(h); }
        else if (LOWORD(w) == ID_IN_CANCEL) { g_inResult = 0; DestroyWindow(h); }
        return 0;
    case WM_CLOSE: g_inResult = 0; DestroyWindow(h); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
void SanitizeName(wchar_t *s) {
    for (wchar_t *c = s; *c; c++) if (wcschr(L"\\/:*?\"<>|", *c) || *c < 32) *c = L'_';
    while (*s == L' ' || *s == L'.') memmove(s, s + 1, wcslen(s) * sizeof(wchar_t));
    size_t n = wcslen(s); while (n && (s[n - 1] == L' ' || s[n - 1] == L'.')) s[--n] = 0;
}
BOOL AskText(HWND owner, const wchar_t *prompt, const wchar_t *def, wchar_t *out, int cap) {
    static BOOL reg = FALSE;
    if (cap < 2 || cap > MAX_PATH) return FALSE;
    if (!owner) owner = g_hwnd;
    if (!reg) {
        WNDCLASSW wc = { 0 };
        wc.lpfnWndProc = InputProc; wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"VDInput"; wc.hCursor = LoadCursor(NULL, IDC_ARROW); wc.hbrBackground = g_brBg;
        RegisterClassW(&wc); reg = TRUE;
    }
    RECT pr; GetWindowRect(owner, &pr);
    DWORD st = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT r = { 0, 0, S(460), S(160) }; AdjustWindowRect(&r, st, FALSE);
    int ww = r.right - r.left, wh = r.bottom - r.top;
    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME, L"VDInput", APP_NAME, st,
                             pr.left + (pr.right - pr.left - ww) / 2, pr.top + (pr.bottom - pr.top - wh) / 3, ww, wh, owner, NULL, NULL, NULL);
    BOOL dark = TRUE; DwmSetWindowAttribute(h, 20, &dark, sizeof(dark));
    HWND lbl = CreateWindowW(L"STATIC", prompt, WS_CHILD | WS_VISIBLE, S(20), S(16), S(420), S(22), h, NULL, NULL, NULL);
    SendMessageW(lbl, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
    g_inEdit = CreateWindowW(L"EDIT", def, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP,
                             S(28), S(54), S(404), S(22), h, NULL, NULL, NULL);
    SendMessageW(g_inEdit, WM_SETFONT, (WPARAM)g_fNorm, TRUE);
    SendMessageW(g_inEdit, EM_SETLIMITTEXT, cap - 1, 0);
    SendMessageW(g_inEdit, EM_SETSEL, 0, -1);
    BtnStyle(Btn(h, TR(L"Tamam"), ID_IN_OK, 232, 104, 100, 36), BST_GREEN, FALSE);
    Btn(h, TR(L"Vazgeç"), ID_IN_CANCEL, 340, 104, 100, 36);
    g_inResult = -1;
    EnableWindow(owner, FALSE);
    ShowWindow(h, SW_SHOW);
    SetFocus(g_inEdit);
    MSG msg;
    while (g_inResult < 0 && GetMessageW(&msg, NULL, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.hwnd == g_inEdit) {
            if (msg.wParam == VK_RETURN) { SendMessageW(h, WM_COMMAND, ID_IN_OK, 0); continue; }
            if (msg.wParam == VK_ESCAPE) { SendMessageW(h, WM_COMMAND, ID_IN_CANCEL, 0); continue; }
        }
        TranslateMessage(&msg); DispatchMessageW(&msg);
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    if (g_inResult != 1) return FALSE;
    lstrcpynW(out, g_inBuf, cap);
    return out[0] != 0;
}
BOOL AskName(HWND owner, const wchar_t *prompt, const wchar_t *def, wchar_t *out) {
    if (!AskText(owner, prompt, def, out, MAX_PATH)) return FALSE;
    SanitizeName(out);
    return out[0] != 0;
}
BOOL ChooseFolder(HWND owner, const wchar_t *title, wchar_t *out) {
    BROWSEINFOW bi; memset(&bi, 0, sizeof(bi));
    bi.hwndOwner = owner ? owner : g_hwnd;
    bi.lpszTitle = title;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return FALSE;
    BOOL ok = SHGetPathFromIDListW(pidl, out);
    CoTaskMemFree(pidl);
    return ok;
}
void SetClipboardTextW(const wchar_t *t) {
    if (!t || !OpenClipboard(g_hwnd)) return;
    size_t n = (wcslen(t) + 1) * sizeof(wchar_t);
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n);
    if (g) {
        void *dst = GlobalLock(g);
        if (dst) { memcpy(dst, t, n); GlobalUnlock(g); }
        if (!dst || !EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, g)) GlobalFree(g);
    }
    CloseClipboard();
}
static BOOL ExtIn(const wchar_t *n, const wchar_t *const *list) {
    const wchar_t *e = wcsrchr(n, L'.');
    if (!e) return FALSE;
    for (int i = 0; list[i]; i++) if (!lstrcmpiW(e, list[i])) return TRUE;
    return FALSE;
}
BOOL IsVideoExt(const wchar_t *n) { static const wchar_t *L[] = { L".mp4", L".mkv", L".webm", L".m4v", L".mov", L".avi", NULL }; return ExtIn(n, L); }
BOOL IsAudioExt(const wchar_t *n) { static const wchar_t *L[] = { L".mp3", L".m4a", L".opus", L".ogg", L".wav", L".flac", NULL }; return ExtIn(n, L); }
const wchar_t *MenuEsc(const wchar_t *s) {
    static wchar_t out[MAX_PATH * 2 + 8]; int k = 0;
    for (; *s && k < (int)ARRAYSIZE(out) - 2; s++) { if (*s == L'&') out[k++] = L'&'; out[k++] = *s; }
    out[k] = 0; return out;
}
void MenuUnesc(wchar_t *s) {
    wchar_t *d = s;
    for (; *s; s++) { *d++ = *s; if (*s == L'&' && s[1] == L'&') s++; }
    *d = 0;
}
// Telefonda dik çekilen videolar yatay saklanıp "90 derece döndür" diye işaretlenir; en ve boy buna göre yer değiştirir
BOOL RotatedQuarter(const char *probe) {
    const char *r = strstr(probe, "rotation=");
    if (!r) return FALSE;
    int a = abs(atoi(r + 9)) % 180;
    return a > 45 && a < 135;
}
BOOL IsMediaExt(const wchar_t *n) { return IsVideoExt(n) || IsAudioExt(n); }

void AddTip(HWND ctl, const wchar_t *text) {
    // her üst düzey pencere için ayrı bir ipucu denetimi (oynatıcı ayrı süreç/pencerede çalışır)
    static HWND roots[8], tips[8]; static int nt = 0;
    HWND root = GetAncestor(ctl, GA_ROOT), tip = NULL;
    for (int i = 0; i < nt; i++) if (roots[i] == root && IsWindow(tips[i])) tip = tips[i];
    if (!tip) {
        INITCOMMONCONTROLSEX ic = { sizeof(ic), ICC_WIN95_CLASSES }; InitCommonControlsEx(&ic);
        tip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, root, NULL, NULL, NULL);
        SendMessageW(tip, TTM_SETMAXTIPWIDTH, 0, S(360));
        SendMessageW(tip, TTM_SETDELAYTIME, TTDT_INITIAL, 450);
        SendMessageW(tip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 12000);
        if (nt < 8) { roots[nt] = root; tips[nt] = tip; nt++; } else { roots[7] = root; tips[7] = tip; }
    }
    TTTOOLINFOW ti; memset(&ti, 0, sizeof(ti));
    ti.cbSize = sizeof(ti); ti.uFlags = TTF_IDISHWND | TTF_SUBCLASS; ti.hwnd = GetParent(ctl); ti.uId = (UINT_PTR)ctl; ti.lpszText = (LPWSTR)text;
    LRESULT ok = SendMessageW(tip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
#ifdef VD_TEST
    { char b[160]; snprintf(b, sizeof b, "AddTip pid=%lu root=%p tip=%p ok=%d cnt=%d", GetCurrentProcessId(), (void*)root, (void*)tip, (int)ok, (int)SendMessageW(tip, TTM_GETTOOLCOUNT, 0, 0)); TestLog(b); }
#else
    (void)ok;
#endif
}

// ---------- Windows'un kendi oynatıcısı bu kodeği açabiliyor mu? ----------
// Filmler ve TV / Medya Oynatıcı, Media Foundation çözücülerini kullanır. AV1/HEVC için çoğu bilgisayarda
// Microsoft Store eklentisi gerekir; yoksa dosya "açılmıyor" gibi görünür. Bu yüzden indirme biçimini buna göre seçeriz.
typedef HRESULT (WINAPI *PFN_MFTEnumEx)(GUID, UINT32, const void *, const void *, void ***, UINT32 *);
typedef struct { GUID major, sub; } VdRegType;
int SysCodec(int what) {
    static int cache[4] = { -1, -1, -1, -1 };
    if (what < 1 || what > 3) return 1;
    if (cache[what] >= 0) return cache[what];
    int ok = 0;
    HMODULE h = LoadLibraryW(L"mfplat.dll");
    PFN_MFTEnumEx fn = h ? (PFN_MFTEnumEx)(void *)GetProcAddress(h, "MFTEnumEx") : NULL;
    typedef HRESULT (WINAPI *PFN_MFStartup)(ULONG, DWORD);
    PFN_MFStartup st = h ? (PFN_MFStartup)(void *)GetProcAddress(h, "MFStartup") : NULL;
    if (st) st(0x00020070, 1 /*MFSTARTUP_LITE*/);
    if (fn) {
        static const GUID VIDDEC = { 0xd6c02d4b, 0x6833, 0x45b4, { 0x97, 0x1a, 0x05, 0xa4, 0xb0, 0x4b, 0xab, 0x91 } };
        static const GUID AUDDEC = { 0x9ea73fb4, 0xef7a, 0x4559, { 0x8d, 0x5d, 0x71, 0x9d, 0x8f, 0x04, 0x58, 0xc7 } };
        static const GUID MT_VIDEO = { 0x73646976, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
        static const GUID MT_AUDIO = { 0x73647561, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
        VdRegType t;
        DWORD fourcc = what == 1 ? 0x31305641 /*AV01*/ : what == 2 ? 0x43564548 /*HEVC*/ : 0x0000704F /*Opus*/;
        t.major = what == 3 ? MT_AUDIO : MT_VIDEO;
        t.sub = (GUID){ fourcc, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
        void **acts = NULL; UINT32 n = 0;
        // SYNCMFT|ASYNCMFT|HARDWARE|FIELDOFUSE|LOCALMFT|TRANSCODE_ONLY hariç + SORTANDFILTER
        if (SUCCEEDED(fn(what == 3 ? AUDDEC : VIDDEC, 0x01 | 0x02 | 0x04 | 0x08 | 0x10 | 0x40, &t, NULL, &acts, &n))) {
            ok = n > 0;
            for (UINT32 i = 0; i < n; i++) if (acts[i]) ((IUnknown *)acts[i])->lpVtbl->Release((IUnknown *)acts[i]);
            if (acts) CoTaskMemFree(acts);
        }
    }
    cache[what] = ok;
    return ok;
}

// ---------- güvenlik yardımcıları ----------
// Yalnız gerçek web bağlantıları kabul edilir: http(s) ile başlamalı; boşluk, tırnak ve denetim karakteri içermemeli.
// (Komut satırına giden bağlantının içine fazladan seçenek sıkıştırılamasın; "file:" veya program yolu açılamasın.)
BOOL UrlOk(const wchar_t *u) {
    if (!u) return FALSE;
    size_t n = wcslen(u);
    if (n < 10 || n > 2000) return FALSE;
    if (_wcsnicmp(u, L"https://", 8) && _wcsnicmp(u, L"http://", 7)) return FALSE;
    for (const wchar_t *c = u; *c; c++) if (*c <= 0x20 || *c == 0x7F || *c == L'"' || *c == L'<' || *c == L'>' || *c == L'`' || *c == L'\\') return FALSE;
    return TRUE;
}
// Windows'un kendi programının tam yolu (İndirilenler klasörüne bırakılmış sahte bir "powershell.exe" çalışmasın)
void WinExe(wchar_t *out, const wchar_t *rel) { wchar_t w[MAX_PATH]; GetWindowsDirectoryW(w, MAX_PATH); PathJoin(out, w, rel); }
// Zip açma yedeği (tar başarısız olursa): Windows Gezgini'nin kendi zip desteğiyle, bu sürecin içinde.
// Eskiden gizli bir PowerShell penceresi ("-ExecutionPolicy Bypass") açılıyordu; Bitdefender gibi antivirüsler bunu
// zararlı yazılım davranışı sayıp programı engelleyebiliyordu. Artık hiçbir yerde PowerShell çalıştırılmıyor.
BOOL ShellUnzip(const wchar_t *zip, const wchar_t *dir) {
    HRESULT ci = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    BOOL ok = FALSE; IShellItem *src = NULL, *dst = NULL, *it = NULL; IEnumShellItems *en = NULL; IFileOperation *op = NULL;
    SHCreateDirectoryExW(NULL, dir, NULL);
    if (SUCCEEDED(SHCreateItemFromParsingName(zip, NULL, &IID_IShellItem, (void **)&src)) &&
        SUCCEEDED(SHCreateItemFromParsingName(dir, NULL, &IID_IShellItem, (void **)&dst)) &&
        SUCCEEDED(src->lpVtbl->BindToHandler(src, NULL, &BHID_EnumItems, &IID_IEnumShellItems, (void **)&en)) &&
        SUCCEEDED(CoCreateInstance(&CLSID_FileOperation, NULL, CLSCTX_ALL, &IID_IFileOperation, (void **)&op))) {
        op->lpVtbl->SetOperationFlags(op, FOF_NO_UI | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT | FOF_NOCONFIRMMKDIR);
        int n = 0;
        while (en->lpVtbl->Next(en, 1, &it, NULL) == S_OK) { if (SUCCEEDED(op->lpVtbl->CopyItem(op, it, dst, NULL, NULL))) n++; it->lpVtbl->Release(it); it = NULL; }
        BOOL aborted = FALSE;
        ok = n > 0 && SUCCEEDED(op->lpVtbl->PerformOperations(op)) && SUCCEEDED(op->lpVtbl->GetAnyOperationsAborted(op, &aborted)) && !aborted;
    }
    if (op) op->lpVtbl->Release(op);
    if (en) en->lpVtbl->Release(en);
    if (dst) dst->lpVtbl->Release(dst);
    if (src) src->lpVtbl->Release(src);
    if (SUCCEEDED(ci)) CoUninitialize();
    return ok;
}
// Klasörü Gezgin'de aç / dosyayı Gezgin'de seçili göster (tam yol ile)
void ExplorerOpen(const wchar_t *args) { wchar_t ex[MAX_PATH]; WinExe(ex, L"explorer.exe"); ShellExecuteW(NULL, L"open", ex, args, NULL, SW_SHOWNORMAL); }
