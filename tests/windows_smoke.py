"""Exercise production pipe ownership, cancellation and playlist I/O on Windows."""
from pathlib import Path
import os
import subprocess
import tempfile

src = Path(__file__).resolve().parents[1] / "src"


def section(file, start, end):
    text = (src / file).read_text(encoding="utf8")
    a = text.index(start)
    return text[a:text.index(end, a)]


code = r'''
#define UNICODE
#define _UNICODE
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <assert.h>
typedef struct { wchar_t path[MAX_PATH]; wchar_t name[MAX_PATH]; } PItem;
''' + section("util.c", "BOOL WriteBytes(", "BOOL FileExists(") + section(
    "util.c", "void PathJoin(", "int Msg(") + section(
    "util.c", "BOOL StartPiped(", "DWORD RunHidden(") + section(
    "player.c", "static BOOL PlayerTemp(wchar_t *dir) {", "void PlayerOpenListFile(") + r'''
int main(int argc, char **argv) {
    if (argc == 2) {
        if (!strcmp(argv[1],"wait")) { Sleep(30000); return 0; }
        DWORD out;
        return !WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),"done",4,&out,NULL);
    }
    wchar_t exe[MAX_PATH], cmd[MAX_PATH+32];
    assert(GetModuleFileNameW(NULL,exe,MAX_PATH) < MAX_PATH);
    SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
    HANDLE other, writer, rd, job, slot=NULL;
    assert(CreatePipe(&other,&writer,&sa,0));
    volatile LONG stop=0; PROCESS_INFORMATION pi;
    swprintf(cmd,MAX_PATH+32,L"\"%ls\" wait",exe);
    assert(StartTask(cmd,NULL,0,&rd,&job,&pi,&slot,&stop));
    CloseHandle(writer);
    DWORD bytes=0;
    assert(!PeekNamedPipe(other,NULL,0,NULL,&bytes,NULL) && GetLastError()==ERROR_BROKEN_PIPE);
    CloseHandle(other);
    StopTask(&slot,&stop,TRUE);
    assert(WaitForSingleObject(pi.hProcess,5000)==WAIT_OBJECT_0);
    ReleaseTask(&slot);
    CloseHandle(rd); CloseHandle(job); CloseHandle(pi.hProcess);
    StopTask(&slot,&stop,TRUE);
    assert(!StartTask(cmd,NULL,0,&rd,&job,&pi,&slot,&stop));
    stop=0;
    swprintf(cmd,MAX_PATH+32,L"\"%ls\" echo",exe);
    assert(StartTask(cmd,NULL,0,&rd,&job,&pi,&slot,&stop));
    assert(WaitForSingleObject(pi.hProcess,5000)==WAIT_OBJECT_0);
    char data[8]={0};
    assert(ReadFile(rd,data,sizeof(data),&bytes,NULL) && bytes==4 && !strcmp(data,"done"));
    ReleaseTask(&slot);
    CloseHandle(rd); CloseHandle(job); CloseHandle(pi.hProcess);
    puts("Pipe isolation, cancellation and child output passed");
    PItem item={L"C:\\sample.mp4",L"\u00e7\u011f\u015f"};
    wchar_t dir[MAX_PATH], path[MAX_PATH], title[MAX_PATH];
    assert(PlayerTemp(dir) && GetTempFileNameW(dir,L"vdt",0,path));
    assert(WriteListFile(path,&item,1,0,L"one"));
    int n, start;
    PItem *it=ReadListFile(path,&n,&start,title);
    assert(it && n==1 && start==0 && !wcscmp(title,L"one") && !wcscmp(it[0].name,item.name));
    free(it);
    HANDLE f=CreateFileW(path,GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,0,NULL);
    assert(f!=INVALID_HANDLE_VALUE && WriteBytes(f,"bad",3));
    CloseHandle(f);
    assert(!ReadListFile(path,&n,&start,title) && n==0);
    assert(DeleteFileW(path));
    puts("Windows playlist round trip and truncated input passed");
}
'''
with tempfile.TemporaryDirectory() as folder:
    source = Path(folder) / "smoke.c"
    source.write_text(code, encoding="utf8")
    exe = Path(folder) / "smoke.exe"
    if os.name == "nt":
        subprocess.run(["clang", "-std=c11", str(source), "-o", str(exe)], check=True)
        subprocess.run([exe], check=True, timeout=25)
    else:
        import sys
        subprocess.run([sys.executable, "-m", "ziglang", "cc", "-target", "x86_64-windows-gnu",
                        str(source), "-o", str(exe)], check=True)
        print("Cross-compiled only. Run on Windows to execute.")
