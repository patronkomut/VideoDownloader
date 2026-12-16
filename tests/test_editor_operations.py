"""Exercise the real split command and render filters with a small timeline."""
from pathlib import Path
import shutil
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / 'src/editor.c').read_text(encoding='utf8')


def block(begin, end):
    start = src.index(begin)
    return src[start:src.index(end, start)]


def function(signature):
    return block(signature, '\n}') + '\n}\n'


code = r'''
#include <assert.h>
#include <wchar.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
typedef void *HBITMAP;
typedef int BOOL;
enum { MAX_PATH=260, FALSE=0, TRUE=1, NFILT=1 };
''' + block('#define MAXV ', 'enum { K_VOL') + block('typedef struct { const wchar_t *name, *cat', 'static int KfCount(') + r'''
static const char *FILTFF[] = {""};
static TL T;
static Media M[1];
static int selType, selIdx, pushes;
static double playhead=2;
#define SetStatusText(...) ((void)0)
#define PushUndo() (++pushes)
#define Changed() ((void)0)
#define UpdateProps() ((void)0)
#define SeekTo(...) ((void)0)
#define Relayout() ((void)0)
#define KfSplit(...) ((void)0)
#define ClipAt(t,loc) (*(loc)=t,0)
#define SpStart(t,i) 0.
#define SpDur(t,i) 4.
#define VEff(i) 4.
''' + function('static void Split(void) {') + function('static int BuildVChain(') + r'''
int main(int argc, char **argv) {
    T.nv=1;
    VClip *v=&T.v[0]; v->speed=v->vol=1; v->zoom=100; v->out=4;
    if(argc>1) {
        char out[8192];
        for(int i=1;i<NFX;i++) {
            v->fx[0]=i; v->fxa[0]=FX[i].def;
            BuildVChain(0,160,90,0,4,out,sizeof out,"a");
            puts(out);
        }
        return 0;
    }
    T.na=MAXA; T.nt=MAXT; T.no=MAXO; T.t[0].dur=4;
    for(int type=2;type<=4;type++) {
        selType=type; selIdx=0; Split();
        assert(!pushes && T.nv==1 && v->out==4);
    }
    T.nt=1; selType=3; selIdx=0; T.t[0].start=3;
    Split(); assert(!pushes && T.nv==1 && T.nt==1);
    T.t[0].start=0;
    Split(); assert(pushes==1 && T.nt==2 && T.nv==1 && T.t[0].dur==2);
    selType=1; Split(); assert(pushes==2 && T.nv==2 && T.v[1].in==2);
}
'''
with tempfile.TemporaryDirectory() as folder:
    exe = str(Path(folder)/'editor')
    subprocess.run(['cc','-std=c11','-x','c','-','-lm','-o',exe],input=code,text=True,check=True)
    filters = subprocess.check_output([exe,'filters'], text=True).splitlines()
    subprocess.run([exe],check=True)
    assert len(filters) == 10
    assert 'hue=s=0.0000' in filters[2], filters[2]
    assert 'pixelize=w=18:h=18' in filters[7]
    if shutil.which('ffmpeg'):
        for chain in filters:
            subprocess.run(['ffmpeg','-v','error','-filter_threads','1','-f','lavfi','-i',
                            'testsrc2=s=160x90','-vf',chain,'-frames:v','1','-f','null','-'],
                           check=True,timeout=15)
print('Selected track split and all ten effect filter chains passed')
