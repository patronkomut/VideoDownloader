"""Compile production media helpers with portable fixtures and optional sanitizers."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def function(file, signature):
    source = (ROOT / "src" / file).read_text(encoding="utf8")
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2] + "\n"


code = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef int BOOL;
typedef unsigned UINT32;
typedef unsigned char BYTE;
typedef struct {int ch, bits, isFloat;} Src;
enum {TRUE=1,FALSE=0,MAXA=64,MAXT=300,MAXO=32,MAX_PATH=260};
#define PlayerTemp(dir) (wcscpy(dir,L"C:\\Temp\\"),1)
#define _wcsnicmp wcsncmp
''' + ''.join([
    function("resume.h", "static BOOL ParseRange("),
    function("audio.c", "static float Sample("),
    function("player.c", "static BOOL PlayerHandoff("),
    function("mltw.c", "static int MAssign("),
]) + r'''
int main(void) {
    long long total=0, end=0;
    assert(ParseRange(L"bytes 30-39/100",30,10,&total,&end));
    assert(total==100 && end==40);
    assert(!ParseRange(L"bytes 0-9/100",40,10,&total,&end));
    assert(!ParseRange(L"bytes 40-50/101",40,11,&total,&end));
    assert(!ParseRange(L"bytes 40-50/100",40,10,&total,&end));
    assert(!ParseRange(L"bytes 40-100/100",40,61,&total,&end));
    assert(!ParseRange(L"bytes 40-50/*",40,11,&total,&end));
    assert(!ParseRange(L"bytes 40-50/100x",40,11,&total,&end));
    assert(ParseRange(L"bytes 40-99/100",40,0,&total,&end) && end==total);
    Src s={2,24,0};
    BYTE bytes[]={0,0,128,255,255,127,0,0,0,0,0,64};
    assert(Sample(&s,bytes,0,0)==-1.0f && Sample(&s,bytes,0,1)>0.999f);
    assert(Sample(&s,bytes,1,1)==0.5f);
    s.bits=16; BYTE unaligned[]={0,0,128,0,64};
    assert(Sample(&s,unaligned+1,0,0)==-1.0f && Sample(&s,unaligned+1,0,1)==0.5f);
    assert(PlayerHandoff(L"C:\\Temp\\vd_oynat_1024_12345.txt"));
    assert(!PlayerHandoff(L"C:\\Temp\\vd_oynat_1024_1.txt.bak"));
    assert(!PlayerHandoff(L"C:\\Temp\\notes.txt"));
    assert(!PlayerHandoff(L"C:\\Other\\vd_oynat_1024_1.txt"));
    double st[MAXT]={0}, du[MAXT]; int track[MAXT];
    for (int i=0;i<MAXT;++i) du[i]=1;
    assert(MAssign(MAXT,st,du,track)==MAXT);
    for (int i=0;i<MAXT;++i) assert(track[i]==i);
    for (int i=0;i<MAXT;++i) st[i]=i;
    assert(MAssign(MAXT,st,du,track)==1);
}
'''
with tempfile.TemporaryDirectory() as directory:
    exe = str(Path(directory) / "media")
    flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-no-pie"] if os.getenv("VD_SANITIZE") else []
    subprocess.run(["cc", "-std=c11", *flags, "-x", "c", "-", "-o", exe],
                   text=True, input=code, check=True)
    subprocess.run([exe], check=True)
print("Range, audio, playlist and overlapping track checks passed")
