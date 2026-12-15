"""Exercise the editor's actual autosave decisions against simulated Windows I/O."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[1] / 'src/editor_project.h').read_text(encoding='utf8')


def function(signature):
    i = source.index(signature)
    return source[i:source.index('\n}', i) + 2] + '\n'


code = r'''
#include <assert.h>
#include <wchar.h>
typedef int DWORD, BOOL;
typedef struct { int wYear,wMonth,wDay,wHour,wMinute,wSecond; } SYSTEMTIME;
enum { TRUE=1,FALSE=0,MAX_PATH=260,INVALID_FILE_ATTRIBUTES=-1,ERROR_FILE_NOT_FOUND=2,ERROR_FILE_EXISTS=80,ERROR_ALREADY_EXISTS=183 };
static wchar_t E_proj[]=L"auto", g_dirE[]=L"edited", E_recovery[MAX_PATH], E_backup[MAX_PATH];
static BOOL E_partial,E_guardAuto,E_notice,E_savePending;
static int attrs, error, mockLoaded, success=1, attempts, originals, replace, warnings, taken;
#define GetFileAttributesW(p) attrs
#define GetLastError() error
#define ReadProject(p) mockLoaded
#define GetLocalTime(p) (*(p)=(SYSTEMTIME){2026,12,15,10,1,3})
#define wsprintfW(out,fmt,dir,...) swprintf(out,MAX_PATH,L"%ls%04d%02d%02d%02d%02d%02d%02d",dir,__VA_ARGS__)
#define FileExists(p) (taken-- > 0)
#define lstrcpynW(out,s,n) wcscpy(out,s)
#define SetStatusText(s) (++warnings)
static int copyOk, copyTaken, copies;
static BOOL CopyStub(void) {
    if (copyTaken > 0) { copyTaken--; error = ERROR_FILE_EXISTS; return FALSE; }
    if (!copyOk) { error = 5; return FALSE; }
    copies++;
    return TRUE;
}
#define CopyFileW(from,to,failIfExists) CopyStub()
#define SHCreateDirectoryExW(a,b,c) 0
static BOOL WriteProject(const wchar_t *p, BOOL overwrite) {
    attempts++; replace=overwrite;
    if(!wcscmp(p,E_proj)) originals++;
    return success;
}
''' + function('static BOOL SaveRecovery(') + function('static void AutoSave(') + function('static BOOL BackupStartupProject(') + function('static void RestoreProject(') + r'''
int main(void) {
    attrs=INVALID_FILE_ATTRIBUTES; error=ERROR_FILE_NOT_FOUND;
    RestoreProject(); AutoSave();
    assert(!E_guardAuto && !attempts);
    error=5;
    RestoreProject();
    assert(E_guardAuto && E_notice);
    attrs=0; mockLoaded=0;
    RestoreProject(); AutoSave();
    assert(E_guardAuto && E_notice && !attempts);
    E_savePending=1; success=0;
    AutoSave();
    assert(E_savePending && !originals && !E_recovery[0] && warnings==1);
    success=1; taken=1;
    AutoSave();
    assert(!replace && !originals && !E_savePending && E_recovery[0] && taken==-1);
    E_savePending=1;
    AutoSave();
    assert(replace && !originals && attempts==3);
    E_guardAuto=0; E_partial=1; mockLoaded=1;
    RestoreProject();
    assert(E_guardAuto && E_notice);
    E_partial=0; E_savePending=1;
    AutoSave();
    assert(!originals);
    E_guardAuto=0; E_savePending=1;
    AutoSave();
    assert(originals==1 && replace);
    E_partial=1; E_savePending=1;
    AutoSave();
    assert(originals==1);
    // Once the startup file is copied, autosave continues on the original path.
    int before=originals;
    E_guardAuto=0; E_partial=1; E_notice=0; E_savePending=0; mockLoaded=1; copyOk=1; copyTaken=1; attrs=0;
    RestoreProject();
    assert(!E_guardAuto && !E_partial && E_notice && E_backup[0] && copies==1 && copyTaken==0);
    assert(originals==before+1 && replace && !E_savePending);
    E_partial=0; E_notice=0; mockLoaded=0;
    RestoreProject();
    assert(!E_guardAuto && E_notice && copies==2 && originals==before+2);
    // Without a copy, the unreadable original stays protected.
    E_notice=0; E_backup[0]=0; copyOk=0;
    RestoreProject();
    assert(E_guardAuto && E_notice && !E_backup[0] && copies==2 && originals==before+2);
}
'''
with tempfile.TemporaryDirectory() as d:
    binary = str(Path(d) / 'recovery')
    subprocess.run(['cc', '-std=c11', '-x', 'c', '-', '-o', binary], input=code, text=True, check=True)
    subprocess.run([binary], check=True)
print('Startup backup, recovery, collision, failed write and retry checks passed')
