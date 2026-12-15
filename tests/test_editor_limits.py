"""Run the editor's real insertion and stream-copy checks on all four track types."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[1] / 'src/editor.c').read_text(encoding='utf8')


def section(first, last):
    start = source.index(first)
    return source[start:source.index(last, start)]


code = r'''
#include <assert.h>
#include <wchar.h>
#include <string.h>
typedef void *HBITMAP;
typedef int BOOL;
enum { MAX_PATH=260, FALSE=0, TRUE=1 };
''' + section('#define MAXV ', 'enum { K_VOL') + r'''
static TL T;
static Media M[1];
static int selType, selIdx, pushes, changes;
static double playhead;
#define PushUndo() (++pushes)
#define Changed() (++changes)
#define SetStatusText(s) ((void)0)
#define UpdateProps() ((void)0)
#define SeekTo(t) ((void)0)
#define ClipAt(t,loc) (-1)
#define VEff(i) 1
#define SpStart(t,i) 0
#define SpDur(t,i) 1
#define ProjAspect() 1.
#define lstrcmpiW wcscmp
''' + section('static int SpN(', '\n') + '\n' + section('static int CB_type', '\n}\nstatic void Duplicate(') + '\n}\n' + section('static void Duplicate(void) {','\n}') + '\n}\n' + section('static BOOL LosslessOK(void) {','\n}') + r'''
}
int main(void) {
    int *count[] = {0, &T.nv, &T.na, &T.nt, &T.no};
    const int limit[] = {0, MAXV, MAXA, MAXT, MAXO};
    for (int t=1; t<=4; ++t) {
        selType=t;
        *count[t]=limit[t]-1;
        selIdx=*count[t]; pushes=changes=CB_type=0;
        CopySel(); Duplicate();
        assert(!CB_type && !pushes && !changes);
        selIdx--;
        CopySel(); Duplicate();
        assert(CB_type==t && *count[t]==limit[t] && pushes==1 && changes==1);
        Duplicate(); Paste();
        assert(*count[t]==limit[t] && pushes==1 && changes==1);
        --*count[t]; Paste();
        assert(*count[t]==limit[t] && pushes==2 && changes==2);
    }
    memset(&T,0,sizeof T);
    assert(!LosslessOK());
    wcscpy(M[0].path,L"clip.mp4");
    T.nv=1; T.v[0].speed=T.v[0].vol=1; T.v[0].zoom=100;
    assert(LosslessOK());
    for(int slot=0; slot<4; ++slot) {
        T.v[0].fx[slot]=1; assert(!LosslessOK()); T.v[0].fx[slot]=0;
    }
    T.v[0].nkf=1; assert(!LosslessOK());
}
'''
with tempfile.TemporaryDirectory() as d:
    exe = str(Path(d) / 'test')
    subprocess.run(['cc','-std=c11','-x','c','-','-o',exe], input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Editor track limits, invalid selection, effects and keyframes passed')
