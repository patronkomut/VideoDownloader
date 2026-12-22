"""Fixes that need no Windows API: audio gaps, editor splitting, progress lines and saved downloads."""
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def text(file):
    return (ROOT / 'src' / file).read_text(encoding='utf8')


def section(file, first, last):
    source = text(file)
    start = source.index(first)
    return source[start:source.index(last, start)]


def function(file, signature):
    return section(file, signature, '\n}') + '\n}\n'


def run(code, name):
    flags = ['-std=c11', '-D_GNU_SOURCE', '-Wall', '-Wno-misleading-indentation']
    if os.environ.get('VD_SANITIZE') == '1':
        flags += ['-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all']
    with tempfile.TemporaryDirectory() as directory:
        binary = str(Path(directory) / name)
        subprocess.run(['cc', *flags, '-x', 'c', '-', '-o', binary, '-lm'], input=code, text=True, check=True)
        subprocess.run([binary], check=True)


# Windows sends no loopback packets while nothing plays. The first sound after the
# silence must land at the moment it was heard, not where the silence began.
run(r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
enum { OUT_RATE = 48000, RING_FRAMES = OUT_RATE * 2 };
typedef struct { float *ring; int rlen; } Src;
''' + function('audio.c', 'static void AlignGap(') + r'''
static float ring[RING_FRAMES * 2];
static Src fresh(int frames) {
    Src s = { ring, frames };
    for (int i = 0; i < RING_FRAMES * 2; i++) ring[i] = i < frames * 2 ? 1 : 9;
    return s;
}
int main(void) {
    // Written up to 125 ms before now, 10 ms of new sound: it starts 115 ms further on.
    Src s = fresh(480);
    AlignGap(&s, 6000);
    assert(s.rlen == 6000 && ring[0] == 0 && ring[5520 * 2 - 1] == 0 && ring[5520 * 2] == 1 && ring[6000 * 2 - 1] == 1);
    // Ordinary jitter and packets that already cover the gap stay untouched.
    s = fresh(5900); AlignGap(&s, 6000); assert(s.rlen == 5900 && ring[0] == 1);
    s = fresh(7000); AlignGap(&s, 6000); assert(s.rlen == 7000 && ring[0] == 1);
    // A long stall never runs past the buffer.
    s = fresh(480); AlignGap(&s, 10000000); assert(s.rlen == RING_FRAMES && ring[RING_FRAMES * 2 - 1] == 1 && ring[0] == 0);
}
''', 'audio')

editor = r'''
#include <assert.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <wchar.h>
typedef void *HBITMAP;
typedef int BOOL;
enum { MAX_PATH=260, FALSE=0, TRUE=1 };
''' + section('editor.c', '#define MAXV ', 'enum { K_VOL') + 'enum { K_VOL' + section('editor.c', 'enum { K_VOL', ';')[len('enum { K_VOL'):] + r''';
static TL T;
static Media M[2];
''' + ''.join(section('editor.c', name, '\n') + '\n' for name in ('static double VEff(', 'static int KfFind(')) + ''.join(function('editor.c', name) for name in (
    'static double KfEval(', 'static void KfSet(', 'static void KfSplit(', 'static void CutClip(')) + r'''
static void reset(void) { memset(&T, 0, sizeof T); memset(M, 0, sizeof M); T.nv = 1; T.v[0].speed = 2; T.v[0].in = 10; T.v[0].out = 30; T.v[0].zoom = 100; M[0].dur = 60; }
#define NEAR(a, b) assert(fabs((a) - (b)) < 1e-3)
int main(void) {
    VClip b;
    reset(); T.v[0].trans = 3; T.v[0].fin = 1; T.v[0].fout = 1;
    CutClip(0, 4, &b);
    NEAR(T.v[0].in, 10); NEAR(T.v[0].out, 18); NEAR(b.in, 18); NEAR(b.out, 30);
    assert(!T.v[0].trans && b.trans == 3 && T.v[0].fin && !T.v[0].fout && !b.fin && b.fout);
    // Reversed: the first part on the timeline is the end of the source.
    reset(); T.v[0].rev = 1; CutClip(0, 4, &b);
    NEAR(T.v[0].in, 22); NEAR(T.v[0].out, 30); NEAR(b.in, 10); NEAR(b.out, 22);
    // Keyframes and the zoom movement continue across the cut (also used when freezing a frame).
    reset(); T.v[0].kb = 3; T.v[0].zoom2 = 200; T.v[0].panx2 = 50;
    KfSet(T.v[0].kf, &T.v[0].nkf, K_BRI, 0, 0); KfSet(T.v[0].kf, &T.v[0].nkf, K_BRI, 10, 100);
    CutClip(0, 5, &b);
    assert(T.v[0].zoom == 100 && T.v[0].zoom2 == 150 && b.zoom == 150 && b.zoom2 == 200 && T.v[0].panx2 == 25 && b.panx == 25);
    NEAR(KfEval(T.v[0].kf, T.v[0].nkf, K_BRI, 5, 0), 50); NEAR(KfEval(b.kf, b.nkf, K_BRI, 0, 0), 50); NEAR(KfEval(b.kf, b.nkf, K_BRI, 5, 0), 100);
    reset(); M[0].isImage = 1; CutClip(0, 4, &b); NEAR(T.v[0].out, 14); NEAR(b.in, 14);
}
'''
run(editor, 'editor')

# The title is the last progress field, so a title containing "|" keeps the speed and time left intact.
template = re.search(r'progress = L"download:YUZDE\|([^"]+)"', text('download.c')).group(1)
fields = template.split('|')
assert [f.split('.')[-1].strip('_)s').replace('_str', '') for f in fields] == ['percent', 'playlist_index', 'n_entrie', 'peed', 'eta', 'title'], fields
handler = function('download.c', 'static void HandleLine(')
assert 'k >= 6 && p[5][0]' in handler and 'k >= 4 ? p[3]' in handler and 'k >= 5 ? p[4]' in handler
# Long titles leave room for the folder and the temporary suffix inside the 260 character limit.
templates = re.findall(r'wcscpy\(out, L"([^"]+)"\)', function('download.c', 'static BOOL BuildCmd('))
assert len(templates) == 3
for t in templates:
    longest = sum(int(n) for n in re.findall(r'\)\.(\d+)s', t))
    assert '%(title)s' not in t and '%(playlist_title|Oynatma listesi)s' not in t and longest <= 160, t

# One damaged entry must not throw away the other saved downloads.
run(r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef int BOOL;
typedef unsigned DWORD;
typedef unsigned char BYTE;
typedef struct { DWORD cbData; BYTE *pbData; } DATA_BLOB;
enum { MAX_PATH = 260, FALSE = 0, TRUE = 1 };
#define ARRAYSIZE(a) (sizeof(a) / sizeof *(a))
#define TR(s) s
#define lstrcpynW(d, s, n) wcsncpy(d, s, (n) - 1)
typedef struct { int id, state, errKind, audio, playlist, quality, subs, sb; wchar_t url[2048], dest[MAX_PATH], page[2048], err[400]; } Job;
static Job *g_jobs[64];
static int g_njobs;
static BOOL blocked;
static BOOL UrlOk(const wchar_t *u) { return !wcsncmp(u, L"https://", 8); }
''' + section('queue.c', 'typedef struct {\n    DWORD audio', 'static BOOL blocked') + '#include <stddef.h>\n' + section('queue.c', 'static DWORD Length(', '\n') + '\n' + function('queue.c', 'static BOOL TicketOk(') + function('queue.c', 'static BOOL Restore(') + r'''
int main(void) {
    static Snapshot s;
    s.magic = QUEUE_MAGIC; s.count = 3;
    for (int i = 0; i < 3; i++) wcscpy(s.ticket[i].url, L"https://example.com/v");
    DATA_BLOB b = { Length(3), (BYTE *)&s };
    int next = 1;
    s.ticket[1].quality = 99;
    assert(Restore(b, &next) && g_njobs == 2 && next == 3);
    while (g_njobs) free(g_jobs[--g_njobs]);
    for (int i = 0; i < 3; i++) s.ticket[i].quality = 99;
    assert(!Restore(b, &next) && !g_njobs);
    b.cbData = 9; assert(!Restore(b, &next));
    s.magic = 0; b.cbData = Length(3); assert(!Restore(b, &next));
}
''', 'queue')
print('Audio gap, clip cutting, progress line and saved download tests passed')
