"""6.3 library, subtitle and page-capture regression tests using production C helpers."""
import os
from pathlib import Path
import subprocess
import tempfile

src = Path(__file__).resolve().parents[1] / "src"


def section(file, start, end="\n}"):
    text = (src / file).read_text(encoding="utf8")
    first = text.index(start)
    last = text.index(end, first)
    return text[first:last] + ("\n}\n" if end == "\n}" else "\n")


code = r'''
#define _GNU_SOURCE
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef int BOOL, HANDLE;
typedef unsigned DWORD;
typedef unsigned long long ULONGLONG;
enum { FALSE, TRUE, MAX_PATH=260, INVALID_HANDLE_VALUE=-1, INVALID_FILE_ATTRIBUTES=-1,
       FILE_ATTRIBUTE_DIRECTORY=16, ERROR_SUCCESS=0, ERROR_NO_MORE_FILES=18,
       ERROR_FILENAME_EXCED_RANGE=206, ERROR_NOT_ENOUGH_MEMORY=8, ERROR_ALREADY_EXISTS=183,
       MOVEFILE_COPY_ALLOWED=2 };
#define ARRAYSIZE(a) (sizeof(a)/sizeof((a)[0]))
#define _wcsnicmp wcsncasecmp
#define _wcsicmp wcscasecmp
#define lstrcmpiW wcscasecmp
#define lstrcpynW wcsncpy
#define UpdateCatchUi() ((void)0)
#define DeleteFileW(path) ((void)0)
#define PathJoin(out,dir,file) swprintf(out,MAX_PATH,L"%ls\\%ls",dir,file)
typedef struct { DWORD dwFileAttributes,nFileSizeLow,nFileSizeHigh; wchar_t cFileName[MAX_PATH]; } WIN32_FIND_DATAW;
static const wchar_t *names[10];
static wchar_t from[10][MAX_PATH], to[10][MAX_PATH];
static int index_, moves, fail, conflict;
static DWORD error;
static DWORD GetLastError(void) { return error; }
static void SetLastError(DWORD code) { error=code; }
#define GetFileAttributesW(path) (conflict ? 0 : INVALID_FILE_ATTRIBUTES)
static BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW *fd) {
    if (!names[index_]) { error=ERROR_NO_MORE_FILES; return FALSE; }
    *fd=(WIN32_FIND_DATAW){.nFileSizeLow=100};
    wcscpy(fd->cFileName,names[index_++]);
    return TRUE;
}
static HANDLE FindFirstFileW(const wchar_t *pat, WIN32_FIND_DATAW *fd) {
    index_=0;
    return FindNextFileW(1,fd) ? 1 : INVALID_HANDLE_VALUE;
}
#define FindClose(h) ((void)0)
static BOOL MoveFileExW(const wchar_t *a,const wchar_t *b,DWORD flags) {
    wcscpy(from[moves],a); wcscpy(to[moves],b);
    if (++moves==fail) { error=ERROR_ALREADY_EXISTS; return FALSE; }
    return TRUE;
}
typedef struct { int isPl,man,order; ULONGLONG added; wchar_t name[8]; } Ent;
static int L_cmpInPl;
''' + ''.join([
    section('library.c', 'static BOOL ParseTime('),
    section('library.c', 'static BOOL SidecarSuffix(', 'static BOOL LibMoveFile('),
    section('library.c', 'static int CmpName(const void *a, const void *b) {'),
    section('library.c', 'static int CmpMan('),
    section('util.c', 'BOOL UrlOk('),
    section('login.c', 'static int L_catch', 'static const wchar_t *L_page'),
    section('login.c', 'static BOOL HasI('),
    section('login.c', 'static void AddCand(', 'static HRESULT STDMETHODCALLTYPE Resp_Invoke('),
    section('download.c', 'static void TemplateLiteral('),
    section('player.c', 'typedef struct {\n    wchar_t path[MAX_PATH], url[2048]', 'static volatile LONG P_subBusy'),
    section('player.c', 'static void SaveSubtitles('),
]) + r'''
int main(void) {
    double t;
    assert(ParseTime(L"1:25",&t) && t==85);
    assert(ParseTime(L" 1:02:03,5 ",&t) && t==3723.5);
    assert(ParseTime(L"90.25",&t) && t==90.25);
    const wchar_t *bad[]={L"",L":1",L"1:",L"1::2",L"1:60",L"1.2.3",L"1:2:3:4",L"1 2",L"1_25",L"1.2:03",L"-2",L"99999999999999"};
    for (size_t i=0;i<ARRAYSIZE(bad);i++) assert(!ParseTime(bad[i],&t));
    Ent video={.man=1}, playlist={.man=2,.isPl=1}, fresh={0};
    assert(CmpMan(&video,&playlist)<0 && CmpMan(&playlist,&video)>0);
    assert(CmpMan(&fresh,&video)<0);
    L_cmpInPl=1;
    assert(CmpMan(&fresh,&video)>0);

    const wchar_t *a=L"C:\\Film.mp4", *b=L"D:\\TV\\New (2).mp4";
    names[0]=L"Film.mp4"; names[1]=L"Film.srt"; names[2]=L"Film.EN-us.forced.SRT";
    names[3]=L"Film.2.srt"; names[4]=L"Film.notes.txt"; names[5]=L"Film.other.en.vtt";
    assert(MoveMediaFiles(a,b,2) && moves==3);
    assert(!wcscmp(to[0],L"D:\\TV\\New (2).srt") && !wcscmp(to[1],L"D:\\TV\\New (2).EN-us.forced.SRT"));
    assert(!wcscmp(from[2],a) && !wcscmp(to[2],b));
    moves=0; conflict=1;
    assert(!MoveMediaFiles(a,b,0) && !moves && error==ERROR_ALREADY_EXISTS);
    conflict=0; fail=3;
    assert(!MoveMediaFiles(a,b,0) && moves==5);
    assert(!wcscmp(from[3],to[1]) && !wcscmp(to[3],from[1]));
    assert(!wcscmp(from[4],to[0]) && !wcscmp(to[4],from[0]));

    SubJob j={.path=L"C:\\show.1.mp4",.out="download"};
    names[0]=L"sub.en.srt"; names[1]=L"sub.tr.vtt"; names[2]=L"sub.en.srt.part"; names[3]=NULL;
    moves=0; fail=1;
    SaveSubtitles(&j,L"C:\\stage");
    assert(j.count==1 && j.error==ERROR_ALREADY_EXISTS);
    assert(!wcscmp(j.saved[0],L"C:\\show.1.tr.vtt"));
    j.count=0; j.out=NULL;
    SaveSubtitles(&j,L"C:\\stage");
    assert(!j.count && moves==2);

    Cand candidates[64]={0};
    L_cand=candidates;
    AddCand(L"https://site/clip.mp4.jpg",L"image/jpeg",900000);
    AddCand(L"https://site/clip.mp4",L"text/html",900000);
    AddCand(L"https://site/part.m4s",L"video/mp4",900000);
    AddCand(L"https://site/teaser.mp4",L"video/mp4",1024);
    AddCand(L"https://site/movie\".mp4",L"video/mp4",900000);
    assert(BestCand()==-1);
    AddCand(L"https://site/video.MP4?fmt=1",L"",900000);
    AddCand(L"https://site/video.MP4?fmt=1",L"",1000000);
    assert(L_nCand==1 && candidates[0].size==1000000);
    AddCand(L"https://site/master.m3u8",L"",0);
    assert(BestCand()==1);
    L_picked=1;
    AddCand(L"https://site/late.mpd",L"",0);
    assert(L_nCand==2);
    wchar_t escaped[32];
    TemplateLiteral(escaped,L"100% video",4);
    assert(!wcscmp(escaped,L"100%%"));
}
'''
with tempfile.TemporaryDirectory() as folder:
    exe = str(Path(folder) / 'check')
    flags = ['-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie'] if os.getenv('VD_SANITIZE') else []
    subprocess.run(['cc', '-std=c11', *flags, '-x', 'c', '-', '-o', exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True)
print('Thumbnail time, ordering, file moves, subtitle staging and capture checks passed')
