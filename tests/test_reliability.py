"""Run production C functions against deterministic I/O and queue failures."""
from pathlib import Path
import subprocess
import tempfile
import unittest


def function(file, signature):
    source = (Path(__file__).resolve().parents[1] / "src" / file).read_text(encoding="utf8")
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2] + "\n"


CODE = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef int BOOL, HANDLE;
typedef unsigned DWORD;
typedef struct { long long QuadPart; } LARGE_INTEGER;
enum { FALSE, TRUE, MAX_PATH=260, MAXM=2, MAXV=2, MAXT=2, MAXA=2, MAXO=2, MAXMK=2,
       INVALID_HANDLE_VALUE=-1, MOVEFILE_REPLACE_EXISTING=1, MOVEFILE_COPY_ALLOWED=2,
       MOVEFILE_WRITE_THROUGH=8 };
static int partial, nul, flush=1, closed=1, moves, fail, deleted, flags;
#define CreateFileW(...) 1
#define GetFileSizeEx(f,p) ((p)->QuadPart=3,1)
#define ReadFile(f,b,n,r,o) (memcpy(b,nul?"a\0c":"abc",n),*(r)=n-partial,1)
#define CloseHandle(f) closed
#define FlushFileBuffers(f) flush
#define DeleteFileW(p) (++deleted)
#define MoveFileExW(a,b,c) (flags=(c),++moves!=fail)
#define lstrcpynW wcsncpy
#define wsprintfW(buf,...) wcscpy(buf,L"out")
static int R_nseg=2;
static wchar_t R_lastFile[MAX_PATH];
typedef struct {int state,running,stop,ck,imp,errKind,caught,subWarn; wchar_t err[300],subErr[200];} Job;
static Job job, *g_jobs[]={&job};
static int g_njobs=1, starts, removed;
#define StartNext() (++starts)
static int catches;
#define CatchJob(j) (++catches, 0)
#define RemoveJob(j) (++removed)
#define StopJob(j,v) ((j)->stop=(v))
#define LibRefresh() ((void)0)
#define _snwprintf swprintf
#define PathJoin(out,dir,fn) wcscpy(out,fn)
#define INVALID_FILE_ATTRIBUTES -1
#define ERROR_FILE_NOT_FOUND 2
#define GetLastError() error
#define GetFileAttributesW(p) (++queries<=taken?0:-1)
#define Msg(...) ((void)0)
static wchar_t g_dirE[]=L"dir", E_expOut[MAX_PATH];
static int error=2, queries, taken=1;
''' + function("editor_project.h","static BOOL ProjectFrame(") + function("editor.c","static BOOL SelectExportPath(") + (
    function("util.c","char *ReadTextFile(") + function("util.c","BOOL CommitFile(") +
    function("recorder.c","static BOOL RecoverSegments(") +
    function("download.c","void DlCancel(") + function("download.c","void DlResume(")
) + r'''
#define frame(x) ProjectFrame(x,sizeof(x)-1)
int main(void) {
    assert(frame("VDPROJE\t4\nP\t0\t0\t0\n"));
    assert(!frame("VDPROJE\t4\nP\t0"));
    assert(!frame("VDPROJE\t5\nP\t0\n"));
    assert(!frame("VDPROJE\t4\nM\tx\n"));
    assert(!frame("VDPROJE\t4\nP\t0\nV\tx\nV\ty\nV\tz\n"));
    assert(SelectExportPath(L"a",L".mp4") && !wcscmp(E_expOut,L"a (2).mp4"));
    taken=999; queries=0; assert(!SelectExportPath(L"a",L".mp4"));
    error=5; assert(!SelectExportPath(L"a",L".mp4"));
    wchar_t name[260]; wmemset(name,L'a',259); name[259]=0;
    error=2; assert(!SelectExportPath(name,L".mp4"));
    char *s=ReadTextFile(L"x",3); assert(s && !strcmp(s,"abc")); free(s);
    assert(!ReadTextFile(L"x",2));
    partial=1; assert(!ReadTextFile(L"x",3));
    partial=0; nul=1; assert(!ReadTextFile(L"x",3));
    assert(!CommitFile(1,L"tmp",L"dst",0));
    flush=0; assert(!CommitFile(1,L"tmp",L"dst",1));
    flush=1; closed=0; assert(!CommitFile(1,L"tmp",L"dst",1));
    assert(!moves && deleted==3);
    closed=1; fail=1; assert(!CommitFile(1,L"tmp",L"dst",1));
    assert(CommitFile(1,L"tmp",L"dst",1) && flags==9 && deleted==4);
    moves=0; fail=2;
    assert(!RecoverSegments(L"clip.mp4") && moves==2 && flags==2 && deleted==4);
    assert(RecoverSegments(L"clip.mp4") && moves==4);
    job.running=1; job.state=3;
    DlCancel(0); DlCancel(0); DlResume(0);
    assert(!removed && !starts && job.stop==2);
    job.running=0; DlResume(0); assert(starts==1 && !job.state);
    DlCancel(0); assert(removed==1);
    job.state=3; job.errKind=3; DlResume(0); assert(catches==1 && starts==1 && job.state==3);
}
'''


class ReliabilityTests(unittest.TestCase):
    def test_faults(self):
        with tempfile.TemporaryDirectory() as directory:
            exe = str(Path(directory) / "faults")
            subprocess.run(["cc", "-std=c11", "-x", "c", "-", "-o", exe],
                           input=CODE, text=True, check=True)
            subprocess.run([exe], check=True)


if __name__ == "__main__":
    unittest.main()
