"""Closing during a recording hides the window while the file is finished on the UI thread."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[1] / 'src/recorder.c').read_text(encoding='utf8')


def function(signature):
    i = source.index(signature)
    return source[i:source.index('\n}', i) + 2] + '\n'


code = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef int BOOL;
typedef unsigned long DWORD;
typedef void *HANDLE;
typedef struct { int wYear, wMonth, wDay, wHour, wMinute, wSecond; } SYSTEMTIME;
typedef struct {
    DWORD lStructSize; void *hwndOwner; const wchar_t *lpstrFilter; wchar_t *lpstrFile; DWORD nMaxFile;
    const wchar_t *lpstrInitialDir, *lpstrDefExt, *lpstrTitle; DWORD Flags;
} OPENFILENAMEW;
enum { TRUE = 1, FALSE = 0, MAX_PATH = 260, SW_HIDE = 0, SW_RESTORE = 9,
       OFN_OVERWRITEPROMPT = 2, OFN_PATHMUSTEXIST = 0x800, OFN_NOCHANGEDIR = 8, TIMER_REC = 7 };
typedef struct { wchar_t out[MAX_PATH]; BOOL overwrite; } FinJob;
static void *g_hwnd;
static wchar_t g_dirR[MAX_PATH] = L"C:\\rec";
static int R_state, R_ask, visible = 1, hiddenDuringFinish, finishResult, finished, paused;
#define TR(s) s
#define wsprintfW(out, ...) swprintf(out, MAX_PATH, L"rec.mp4")
#define lstrcpynW(d, s, n) wcsncpy(d, s, n)
static void EndSegment(void) {}
static void KillTimer(void *h, int id) { (void)h; (void)id; }
static void PanelDestroyExt(void) {}
static void UpdateLabels(void) {}
static void SetTitleRec(void) {}
static void SetStatusText(const wchar_t *s) { (void)s; }
static void ShowWindow(void *h, int cmd) { (void)h; visible = cmd != SW_HIDE; }
static void SetForegroundWindow(void *h) { (void)h; }
static void GetLocalTime(SYSTEMTIME *t) { memset(t, 0, sizeof *t); }
static void SHCreateDirectoryExW(void *a, const wchar_t *b, void *c) { (void)a; (void)b; (void)c; }
static BOOL GetSaveFileNameW(OPENFILENAMEW *o) { (void)o; return TRUE; }
static DWORD CommDlgExtendedError(void) { return 0; }
static BOOL FileExists(const wchar_t *p) { (void)p; return FALSE; }
static void PathJoin(wchar_t *out, const wchar_t *a, const wchar_t *b) { swprintf(out, MAX_PATH, L"%ls\\%ls", a, b); }
static BOOL PauseBeforeSave(FinJob *job, BOOL failed) { (void)failed; free(job); paused = 1; return FALSE; }
static DWORD FinishThread(void *p) { hiddenDuringFinish = !visible; finished = 1; free(p); return finishResult; }
static HANDLE CreateThread(void *a, int b, DWORD (*run)(void *), void *p, int c, void *d) {
    (void)a; (void)b; (void)c; (void)d; run(p); return (HANDLE)1;
}
static void CloseHandle(HANDLE h) { (void)h; }
''' + function('static BOOL FinishRecording(') + r'''
int main(void) {
    R_state = 1; finishResult = 0;
    assert(FinishRecording(TRUE) && finished && hiddenDuringFinish && !visible);
    visible = 1; finished = 0; R_state = 2; finishResult = 1;
    assert(!FinishRecording(TRUE) && finished && hiddenDuringFinish && visible);
    visible = 1; finished = 0; hiddenDuringFinish = 0; R_state = 1; finishResult = 0;
    assert(FinishRecording(FALSE) && finished && !hiddenDuringFinish && visible);
    finished = 0; R_state = 3;
    assert(!FinishRecording(TRUE) && !finished && visible);
    R_state = 0;
    assert(FinishRecording(TRUE) && !finished && visible && !paused);
}
'''
with tempfile.TemporaryDirectory() as d:
    binary = str(Path(d) / 'recorder_exit')
    subprocess.run(['cc', '-std=c11', '-x', 'c', '-', '-o', binary], input=code, text=True, check=True)
    subprocess.run([binary], check=True)
print('Recording exit hides the window while finishing and restores it after a failure')
