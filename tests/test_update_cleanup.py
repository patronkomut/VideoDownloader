"""After an update the new build moves the exe that started it to the Recycle Bin.

Builds up to 6.2.3 never wrote GuncellemeOnceki, so an update they started must still
clean up their own file. A recorded path that does not match keeps the file.
A file that could not be removed is remembered and tried again at the next start.
"""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[1] / 'src/guncelle.c').read_text(encoding='utf8')


def function(signature):
    i = source.index(signature)
    return source[i:source.index('\n}', i) + 2] + '\n'


code = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
typedef int BOOL;
typedef unsigned long DWORD;
typedef void *HANDLE;
enum { MAX_PATH = 260 };
#define WINAPI
#define TR(s) s
#define APP_VERSION L"6.2.9"
static const wchar_t *g_ini = L"ayarlar.ini";
static wchar_t selfPath[MAX_PATH], hazir[MAX_PATH], onceki[MAX_PATH], sil[MAX_PATH], status[300], started[MAX_PATH];
static int threads, attempts;
static int fold(const wchar_t *a, const wchar_t *b, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        wint_t x = towlower(a[i]), y = towlower(b[i]);
        if (x != y || !x) return (int)x - (int)y;
    }
    return 0;
}
static int lstrcmpiW(const wchar_t *a, const wchar_t *b) { return fold(a, b, (size_t)-1); }
static int _wcsnicmp(const wchar_t *a, const wchar_t *b, size_t n) { return fold(a, b, n); }
static wchar_t *_wcsdup(const wchar_t *s) { wchar_t *d = malloc((wcslen(s) + 1) * sizeof *d); return d ? wcscpy(d, s) : d; }
static DWORD GetModuleFileNameW(void *m, wchar_t *out, DWORD n) { (void)m; wcsncpy(out, selfPath, n); return (DWORD)wcslen(out); }
static DWORD GetPrivateProfileStringW(const wchar_t *s, const wchar_t *k, const wchar_t *d, wchar_t *out, DWORD n, const wchar_t *f) {
    (void)s; (void)d; (void)f;
    wcsncpy(out, !wcscmp(k, L"GuncellemeHazir") ? hazir : !wcscmp(k, L"GuncellemeOnceki") ? onceki : !wcscmp(k, L"GuncellemeSil") ? sil : L"", n);
    return (DWORD)wcslen(out);
}
static void SaveSetting(const wchar_t *k, const wchar_t *v) {
    if (!wcscmp(k, L"GuncellemeSil")) { assert(v); wcscpy(sil, v); return; }
    assert(!v);
    if (!wcscmp(k, L"GuncellemeHazir")) hazir[0] = 0;
    if (!wcscmp(k, L"GuncellemeOnceki")) onceki[0] = 0;
}
static void SaveSettingInt(const wchar_t *k, int v) { (void)k; (void)v; }
#define wsprintfW(out, ...) ((void)wcscpy(out, L"updated"))
static void SetStatusText(const wchar_t *s) { wcsncpy(status, s, 299); }
static DWORD WINAPI UpdCleanupThread(void *a) { (void)a; return 0; }
static HANDLE CreateThread(void *a, int b, DWORD (*run)(void *), void *p, int c, void *d) {
    (void)a; (void)b; (void)c; (void)d; (void)run;
    ++threads; wcsncpy(started, p, MAX_PATH - 1); free(p); return (HANDLE)1;
}
static void CloseHandle(HANDLE h) { (void)h; }
''' + function('static void UpdCleanup(const') + function('void UpdAfterStart(') + r'''
#define DIR L"C:\\Users\\E\\Downloads"
static void run(const wchar_t *self, const wchar_t *pending, const wchar_t *recorded, const wchar_t *old) {
    wcscpy(selfPath, self); wcscpy(hazir, pending); wcscpy(onceki, recorded);
    status[0] = started[0] = 0; threads = 0; ++attempts;
    UpdAfterStart(old);
}
int main(void) {
    const wchar_t *self = DIR L"\\VideoDownloader 6.2.9.exe", *old = DIR L"\\VideoDownloader.exe";
    // 6.2.3 and older: nothing recorded, the exe that started us is cleaned up.
    run(self, self, L"", old);
    assert(threads == 1 && !wcscmp(started, old) && !hazir[0] && status[0] && !wcscmp(sil, old));
    // Folder names differ only in case.
    run(self, self, L"", L"c:\\users\\e\\downloads\\VideoDownloader.exe");
    assert(threads == 1);
    // 6.2.4 and newer: the recorded path matches.
    run(self, self, old, old);
    assert(threads == 1 && !wcscmp(started, old) && !hazir[0] && !onceki[0]);
    // A recorded path that does not match keeps every file.
    run(self, self, DIR L"\\VideoDownloader 6.2.7.exe", old);
    assert(threads == 0 && !hazir[0] && !onceki[0]);
    // Another folder is never touched, recorded or not.
    run(self, self, L"", L"C:\\Other\\VideoDownloader.exe");
    assert(threads == 0);
    run(self, self, L"C:\\Other\\VideoDownloader.exe", L"C:\\Other\\VideoDownloader.exe");
    assert(threads == 0);
    // Opened normally while the update is pending: the record is cleared, nothing is removed.
    run(self, self, L"", L"");
    assert(threads == 0 && !hazir[0] && !status[0]);
    // The pending update is a different file, so this start is not the update.
    run(self, DIR L"\\VideoDownloader 6.3.0.exe", L"", old);
    assert(threads == 0 && hazir[0] && !status[0]);
    run(self, L"", L"", old);
    assert(threads == 0 && !status[0]);
    // The old exe was in use last time: the next ordinary start tries again.
    wcscpy(sil, old);
    run(self, L"", L"", L"");
    assert(threads == 1 && !wcscmp(started, old));
    assert(attempts == 10);
}
'''
with tempfile.TemporaryDirectory() as d:
    binary = str(Path(d) / 'update_cleanup')
    subprocess.run(['cc', '-std=c11', '-Wall', '-x', 'c', '-', '-o', binary], input=code, text=True, check=True)
    subprocess.run([binary], check=True)
print('Update cleanup removes the starting exe, including updates started by 6.2.3 and older')
