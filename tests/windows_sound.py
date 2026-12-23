"""Records real flashes and tones on a disposable GitHub Windows runner and measures sound against picture.

windows_sound.py <test build> <flas.exe> [--report]     --report: print the numbers, do not judge them
"""
import array
import ctypes
import os
from pathlib import Path
import re
import statistics
import subprocess as sp
import sys
import time

if os.name != 'nt' or os.getenv('GITHUB_ACTIONS') != 'true' or os.getenv('RUNNER_ENVIRONMENT') != 'github-hosted':
    raise SystemExit("Requires a disposable GitHub-hosted Windows runner")
sys.stdout.reconfigure(encoding='utf-8', errors='backslashreplace')
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from release_inventory import payload

build, flasher, report = Path(sys.argv[1]), sys.argv[2], '--report' in sys.argv
work = Path(os.environ['RUNNER_TEMP']) / ('vd-sound-' + build.stem)
work.mkdir()
recordings = work / 'captures'
recordings.mkdir()
profile = Path(os.environ['LOCALAPPDATA']) / 'VideoDownloader'
profile.mkdir(exist_ok=True)
(profile / 'ayarlar.ini').write_text(
    f'[Ayarlar]\nDil=en\nKlasorAdlari=en\nDenoKur2=0\nOtoGuncelle=0\nHataRaporu=2\nKayitKucult=0\nKayitSonraKucult=0\n'
    f'KayitFPS=60\nKayitKlasoru={recordings}\n', encoding='utf-16')
downloads = Path.home() / 'Downloads'
downloads.mkdir(exist_ok=True)
log, command = downloads / 'vd_test_log.txt', downloads / 'vd_test_cmd.txt'
log.unlink(missing_ok=True)
user = ctypes.WinDLL('user32')
user.FindWindowW.restype = ctypes.c_void_p
archive = work / 'tools.zip'
archive.write_bytes(payload(root / 'guncelleme').getbuffer())
tools = profile / f'araclar-{archive.stat().st_size}'
app = work / 'VideoDownloader test.exe'
sp.run([sys.executable, root / 'src/araclar/paketle.py', build, archive, app], check=True)


def wait_for(fn, label, timeout=60):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        if result := fn():
            print('PASS', label, flush=True)
            return result
        time.sleep(.2)
    raise TimeoutError(label + '\n' + logs()[-1500:])


def logs():
    return log.read_text(encoding='utf8', errors='replace') if log.exists() else ''


def send(text):
    start = len(logs())
    command.with_suffix('.tmp').write_bytes((text + '\n').encode())
    command.with_suffix('.tmp').replace(command)
    wait_for(lambda: 'CMD ' + text.splitlines()[-1] in logs()[start:], text.replace('\n', ', '))


def start():
    offset = len(logs())
    process = sp.Popen([app], cwd=work)
    wait_for(lambda: len(logs()) > offset and (tools / 'hazir.txt').exists() and user.FindWindowW('VideoDownloaderWnd', None), 'program open', 100)
    time.sleep(4)
    return process


started = 0


def begin():
    global started
    started = len(re.findall('REC picture zero', logs()))
    known = set(recordings.glob('*.mp4'))
    send('AUDIO 1 0\nRECASK 0\nREC')
    wait_for(lambda: user.FindWindowW('VDRecPanel', None), 'recording', 90)
    time.sleep(3)
    return known


def finish(known):
    send('REC')
    path = wait_for(lambda: next(iter(set(recordings.glob('*.mp4')) - known), None), 'recording saved', 60)
    time.sleep(1)
    return path


def flashes(count):
    out = sp.run([flasher, str(count)], capture_output=True, text=True, timeout=60, check=True).stdout
    print(out, flush=True)
    return [tuple(map(float, m)) for m in re.findall(r'FLASH (\S+) TONE (\S+)', out)]


def onsets(path):
    """Seconds in the file at which the picture turns white and at which a tone starts."""
    out = sp.run([tools / 'ffmpeg.exe', '-hide_banner', '-v', 'error', '-i', path, '-an', '-vf',
                  'crop=200:120:60:60,signalstats,metadata=print:key=lavfi.signalstats.YAVG:file=-', '-f', 'null', '-'],
                 capture_output=True, text=True, check=True).stdout
    light, dark = [], True
    for t, y in re.findall(r'pts_time:(\S+)\s+lavfi\.signalstats\.YAVG=(\S+)', out):
        if dark and float(y) > 150:
            light.append(float(t))
        dark = float(y) < 100 if not dark else float(y) <= 150
    raw = sp.run([tools / 'ffmpeg.exe', '-v', 'error', '-i', path, '-vn', '-af', 'aresample=async=1:first_pts=0', '-ac', '1',
                  '-ar', '48000', '-f', 's16le', '-'], capture_output=True, check=True).stdout
    samples, step = array.array('h', raw[:len(raw) // 2 * 2]), 48
    print(f'sound in the file: {len(samples) / 48000:.2f} s, peak {max(map(abs, samples), default=0)}', flush=True)
    loud, last = [], -48000
    for i in range(0, len(samples) - step, step):
        if max(map(abs, samples[i:i + step])) > 1500:
            if i - last > 24000:
                loud.append(i / 48000)
            last = i
    return light, loud


def measure(path, truth, label, limit=.060):
    light, loud = onsets(path)
    heard = [e for e in truth if e[1]]
    print(label, 'flashes', [round(t, 3) for t in light], 'tones', [round(t, 3) for t in loud], flush=True)
    assert len(light) == len(truth), f'{len(light)} flashes recorded, {len(truth)} shown'
    assert len(loud) == len(heard), f'{len(loud)} tones recorded, {len(heard)} played'
    zero = re.findall(r'REC picture zero (\S+)', logs())
    if zero and len(zero) == started + 1:       # one part: the file's zero on the computer's clock is known
        print(label, 'picture late, ms:', [round((v + float(zero[-1]) - e[0]) * 1000, 1) for e, v in zip(truth, light)],
              'sound late, ms:', [round((v + float(zero[-1]) - e[1]) * 1000, 1) for e, v in zip(heard, loud)], flush=True)
    # The recorder's own error: how far each tone sits from its flash in the file, less how far apart they really were.
    base = {e[0]: v for e, v in zip(truth, light)}
    errors = [(a - base[e[0]] - (e[1] - e[0])) * 1000 for e, a in zip(heard, loud)]
    print(label, 'sound against picture, ms (minus: sound early):', [round(x, 1) for x in errors], 'median', round(statistics.median(errors), 1), flush=True)
    if max(map(abs, errors)) >= limit * 1000:
        wrong.append(f'{label} {[round(x, 1) for x in errors]}')


def device(on):
    print(sp.run([flasher, 'on' if on else 'off'], capture_output=True, text=True, timeout=30, check=True).stdout, flush=True)


wrong = []
process = start()
try:
    known = begin()
    truth = flashes(5)
    measure(finish(known), truth, 'silence between tones:')
    ini = (profile / 'ayarlar.ini').read_text(encoding='utf-16', errors='replace')
    print('method', re.findall(r'Kayit(?:Yontem|Yakalama|Kodek)=\S+', ini))
    if not report:
        known = begin()                       # the playback device goes away during a recording and comes back
        truth = flashes(2)
        device(False)
        time.sleep(1)
        truth += flashes(1)
        device(True)
        time.sleep(3)
        truth += flashes(3)
        assert [bool(e[1]) for e in truth] == [True, True, False, True, True, True], truth
        measure(finish(known), truth, 'device removed and returned:')

        device(False)                         # the recording starts before any playback device exists
        known = begin()
        device(True)
        time.sleep(3)
        truth = flashes(2)
        measure(finish(known), truth, 'device added later:')

        known = begin()                       # paused and resumed: two parts joined
        truth = flashes(2)
        send('PAUSE')
        time.sleep(2)
        send('PAUSE')
        time.sleep(3)
        truth += flashes(2)
        measure(finish(known), truth, 'paused and resumed:')

        known = begin()                       # the program dies while recording
        truth = flashes(2)
        process.kill()
        process.wait()
        time.sleep(4)
        process = start()
        path = wait_for(lambda: next(iter(set(recordings.glob('*.mp4')) - known), None), 'unfinished recording recovered', 60)
        wait_for(lambda: 'REC recovered' in logs(), 'user told about it', 20)
        measure(path, truth, 'recovered:')
        assert not list(Path(os.environ['TEMP']).glob('VideoDownloaderKayit*'))

        # The editor's Export button must reach the editor (it asks for a clip while the timeline is empty).
        send('SEC 2')
        user.GetDlgItem.restype = ctypes.c_void_p
        window = ctypes.c_void_p(user.FindWindowW('VideoDownloaderWnd', None))
        user.PostMessageW(ctypes.c_void_p(user.GetDlgItem(window, 713)), 0x00F5, 0, 0)
        box = wait_for(lambda: user.FindWindowW('#32770', None), 'Export button opens the editor export')
        user.PostMessageW(ctypes.c_void_p(box), 16, 0, 0)
    send('QUIT')
    process.wait(timeout=30)
    print('\n'.join(line for line in logs().splitlines() if ' REC ' in line and 'CMD' not in line))
    if not report:
        assert not wrong, wrong
finally:
    if process.poll() is None:
        print(logs()[-2500:])
        process.kill()
