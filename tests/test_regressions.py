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


# Every packet lands at the moment Windows stamped on it. The test signal is its own clock (the value is
# the time within the second), so any shift, gap or drift between sound and picture can be read from it.
run(r'''
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef int BOOL; typedef unsigned UINT32; typedef unsigned char BYTE;
typedef void IAudioClient; typedef void IAudioCaptureClient;
enum { FALSE, TRUE, OUT_RATE = 48000, RING_FRAMES = OUT_RATE * 2, LAT = OUT_RATE / 8 };
''' + section('audio.c', 'typedef struct {\n    IAudioClient', 'typedef struct {\n    BOOL sys') + function('audio.c', 'static float Raw(')
    + function('audio.c', 'static void Frame(') + function('audio.c', 'static void AddSilence(') + function('audio.c', 'static void Push(')
    + function('audio.c', 'static void Take(') + r'''
static double clock1(double t) { return 0.1 + 0.8 * (t - floor(t)); }
static unsigned seed = 1;
static double noise(void) { seed = seed * 1103515245u + 12345; return ((seed >> 16) & 0x7fff) / 16383.5 - 1; }
// ppm: how much faster the sound card's clock runs; [off, on): nothing plays; [on, ...) optionally another device.
static void play(int rate, double ppm, double seconds, double off, double on, BOOL swap) {
    Src s; memset(&s, 0, sizeof s);
    s.ch = 2; s.rate = rate; s.bits = 32; s.isFloat = TRUE; s.loop = TRUE;
    s.ring = calloc(RING_FRAMES * 2, sizeof(float));
    double real = rate * (1 + ppm / 1e6), next = 0.003, worst = 0, bad = 0;
    int n = rate / 100; float *pk = malloc(n * 2 * sizeof(float)), *out = malloc(OUT_RATE * 2 * sizeof(float));
    long long written = 0; BOOL swapped = FALSE;
    for (double now = 0; now < seconds; now += 0.0103) {
        while (next + n / real <= now) {
            if (next < off || next >= on) {
                if (next >= on && swap && !swapped) { s.placed = FALSE; swapped = TRUE; }   // Reopen() keeps the ring only
                for (int i = 0; i < n; i++) pk[i * 2] = pk[i * 2 + 1] = (float)clock1(next + i / real);
                Push(&s, (BYTE *)pk, n, FALSE, (next + noise() * 0.0013) * OUT_RATE - written);
            }
            next += n / real;
        }
        long long due = (long long)(now * OUT_RATE) - written - LAT;
        if (due <= 0) continue;
        memset(out, 0, (size_t)due * 2 * sizeof(float));
        Take(&s, out, (int)due, 1);
        for (long long i = 0; i < due; i++) {
            double t = (double)(written + i) / OUT_RATE, p = t - floor(t);
            if (t < 0.02 || p < 0.03 || p > 0.97) continue;
            if (t > off - 0.02 && t < on + 0.02) { if (t > off + 0.02 && t < on - 0.02) assert(out[i * 2] == 0); continue; }
            double e = fabs(out[i * 2] - clock1(t)) / 0.8;
            if (e > worst) worst = e;
            if (e > 0.012) bad++;
        }
        written += due;
    }
    printf("  %d Hz %+.0f ppm %.0f s: worst %.1f ms\n", rate, ppm, seconds, worst * 1000);
    assert(bad == 0);
    free(s.ring); free(pk); free(out);
}
int main(void) {
    play(48000, 0, 20, 1e9, 1e9, FALSE);
    play(48000, 200, 600, 1e9, 1e9, FALSE);      // ten minutes on a card that runs fast or slow
    play(48000, -200, 600, 1e9, 1e9, FALSE);
    play(44100, 80, 120, 1e9, 1e9, FALSE);
    play(192000, -80, 20, 1e9, 1e9, FALSE);
    play(48000, 50, 20, 5.2, 9.7, FALSE);        // silence, then sound
    play(48000, 50, 20, 5.2, 5.28, TRUE);        // headphones plugged in: a gap shorter than the buffer
    play(48000, 50, 20, 5.2, 6.1, TRUE);
    play(48000, 0, 9, 0, 4, FALSE);              // recording starts in silence

    // A long stall never runs past the buffer, and a late packet never overwrites what was written.
    Src s; memset(&s, 0, sizeof s); s.ch = 2; s.rate = OUT_RATE; s.bits = 32; s.isFloat = TRUE;
    s.ring = calloc(RING_FRAMES * 2, sizeof(float));
    float one[960]; for (int i = 0; i < 960; i++) one[i] = 1;
    Push(&s, (BYTE *)one, 480, FALSE, 1e9); assert(s.rlen == RING_FRAMES);
    s.rlen = 0; s.placed = FALSE; Push(&s, (BYTE *)one, 480, FALSE, -100); assert(s.rlen == 380 && s.ring[0] == 1);
    s.rlen = 0; s.placed = FALSE; Push(&s, (BYTE *)one, 480, FALSE, -1e6); assert(s.rlen == 0);
    // Speech in 5.1 and 7.1 sound is on the centre channel; the bass channel stays out.
    float wide[8] = { .1f, .2f, .5f, .9f, .1f, 0, 0, .1f }, l, r;
    s.ch = 8; s.loop = TRUE; Frame(&s, (BYTE *)wide, 0, &l, &r);
    assert(fabs(l - (.1 + .7071 * .6)) < 1e-4 && fabs(r - (.2 + .7071 * .6)) < 1e-4);
    s.loop = FALSE; Frame(&s, (BYTE *)wide, 0, &l, &r); assert(l == .1f && r == .2f);
    s.ch = 1; Frame(&s, (BYTE *)wide, 0, &l, &r); assert(l == .1f && r == .1f);
    free(s.ring);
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
