"""Run only in an ephemeral GitHub-hosted Windows profile. No test build is uploaded."""
import ctypes
from functools import partial
import hashlib
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
from urllib.request import urlopen
import subprocess as sp
import sys
from threading import Thread
import time
import xml.etree.ElementTree as ET

if os.name != 'nt' or os.getenv('GITHUB_ACTIONS') != 'true' or os.getenv('RUNNER_ENVIRONMENT') != 'github-hosted':
    raise SystemExit("Requires a disposable GitHub-hosted Windows runner")
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from release_inventory import payload
work = Path(os.environ['RUNNER_TEMP']) / 'vd-check'
work.mkdir()
media = work / 'media'
media.mkdir()
recordings = work / 'captures'
recordings.mkdir()
incoming = work / 'inbox'
incoming.mkdir()
profile = Path(os.environ['LOCALAPPDATA']) / 'VideoDownloader'
profile.mkdir()
ini = profile / 'ayarlar.ini'
settings = (f'[Ayarlar]\nDil=en\nDenoKur2=0\nOtoGuncelle=0\nHataRaporu=2\nEditorMotor=0\n'
            f'KayitKucult=0\nKayitSonraKucult=0\nIndirmeKlasoru={incoming}\nKayitKlasoru={recordings}\n')
ini.write_text(settings, encoding='utf-16')
downloads = Path.home() / 'Downloads'
downloads.mkdir(exist_ok=True)
log = downloads / 'vd_test_log.txt'
command = downloads / 'vd_test_cmd.txt'
assert not command.exists() and not log.exists()
user = ctypes.WinDLL('user32')
user.FindWindowW.restype = ctypes.c_void_p
user.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
def window(name='VideoDownloaderWnd'):
    return user.FindWindowW(name, None)


def wait_for(fn, label, timeout=60):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        result = fn()
        if result:
            print('PASS', label)
            return result
        time.sleep(.3)
    raise TimeoutError(label)


def logs():
    return log.read_text(encoding='utf8', errors='replace') if log.exists() else ''


def send(commands, marker=None, timeout=50):
    start = len(logs())
    tmp = command.with_suffix('.tmp')
    tmp.write_bytes((commands+'\n').encode())
    tmp.replace(command)
    marker = marker or 'CMD ' + commands.splitlines()[-1]
    wait_for(lambda: marker in logs()[start:], commands.splitlines()[-1].split()[0], timeout)


def close_window(name):
    hwnd = window(name)
    assert hwnd and user.PostMessageW(hwnd, 16, 0, 0)
    wait_for(lambda: not window(name), 'closed '+name, 20)


def probe(path, kinds, minimum=1):
    data = json.loads(sp.check_output([tools / 'ffprobe.exe','-v','error','-show_streams',
                                       '-show_format','-of','json',path], timeout=30))
    actual = {s['codec_type'] for s in data['streams']}
    duration = float(data['format']['duration'])
    assert kinds <= actual and duration >= minimum, (actual, duration)
    print('PASS', path.name, sorted(actual), duration)


archive = payload(root / 'guncelleme')
zip_path = work / 'tools.zip'
zip_path.write_bytes(archive.getbuffer())
tools = profile / f'araclar-{zip_path.stat().st_size}'
app = work / 'GUI-test.exe'
sp.run([sys.executable, root / 'src/araclar/paketle.py', root / 'src/app.exe', zip_path, app], check=True)
snapshot = json.loads((root / 'tests/inventory-6.2.4.json').read_text())
exe = root / 'VideoDownloader.exe'
assert exe.read_bytes() == (root / 'guncelleme/app.exe').read_bytes()
assert 'vd_test_cmd.txt'.encode('utf-16le') not in exe.read_bytes()
gui = sp.Popen([app], cwd=work)
try:
    wait_for(lambda: log.exists() and (tools/'hazir.txt').exists() and window(), 'first launch and tool extraction', 100)
    for item in snapshot['files']:
        name = item['file']
        path = exe if name == exe.name else root/'src/wv'/name if name == 'WebView2Loader.dll' else tools/name
        assert hashlib.sha256(path.read_bytes()).hexdigest() == item['sha256'], name
    print('PASS',len(snapshot['files']),'component hashes')
    for binary, flag in [('yt-dlp.exe','--version'), ('ffmpeg.exe','-version'), ('ffprobe.exe','-version')]:
        print(binary,sp.check_output([tools/binary,flag],timeout=45).decode(errors='replace').splitlines()[0])
    fixture = media/'sample.mp4'
    sp.run([tools/'ffmpeg.exe','-v','error','-f','lavfi','-i','testsrc2=size=640x360:rate=24',
            '-f','lavfi','-i','sine=frequency=440:sample_rate=48000','-t','5','-c:v','libx264',
            '-preset','ultrafast','-pix_fmt','yuv420p','-c:a','aac',fixture],check=True,timeout=45)
    av = {'video','audio'}
    probe(fixture,av,4.9)
    with ThreadingHTTPServer(('127.0.0.1',0),partial(SimpleHTTPRequestHandler,directory=str(media))) as server:
        Thread(target=server.serve_forever,daemon=True).start()
        send(f'DL 0 0 3 http://127.0.0.1:{server.server_port}/sample.mp4')
        downloaded = wait_for(lambda: next(incoming.glob('*.mp4'),None),'local video download',80)
        server.shutdown()
    time.sleep(2)
    probe(downloaded,av,4.9)
    send(f'OPENP {downloaded}')
    wait_for(lambda: window('VDPlayerTest'), 'player window')
    time.sleep(3)
    close_window('VDPlayerTest')
    send(f'SEC 2\nEDCLEAR\nEDADD {downloaded}')
    send(f'EDLOSS {work/"copy.mp4"}','dışa aktarma bitti')
    probe(work/'copy.mp4',av,4.9)
    broken = work/'broken.vdp'
    broken.write_bytes(b'VDPROJE\t4\nP\t0')
    send(f'EDLOAD {broken}\nEDTRIM 0 0.25 3.75\nEDTXT Video Test\nEDMLT {work/"timeline.mlt"}')
    wait_for(lambda: (work/'timeline.mlt').exists(), 'MLT project')
    assert ET.parse(work/'timeline.mlt').getroot().tag == 'mlt'
    for audio, name in [(0,'render.mp4'),(1,'sound.mp3')]:
        send(f'EDEXP 0 360 {audio} {work/name}','dışa aktarma bitti',90)
        probe(work/name,{'audio'} if audio else av,3)
    send('SEC 1\nAUDIO 0 0\nREC')
    time.sleep(6)
    send('PAUSE',timeout=100)
    time.sleep(1)
    send('PAUSE')
    time.sleep(4)
    send('REC')
    capture = wait_for(lambda: next(recordings.glob('*.mp4'),None), 'virtual desktop pause and resume',100)
    probe(capture,{'video'},2)
    send('QUIT')
    assert gui.wait(timeout=25)==0
finally:
    if gui.poll() is None:
        print(logs()[-2400:])
        gui.kill()
        gui.wait()
    for path in work.glob('*.txt'):
        print(path.name, path.read_text(errors='replace')[-500:])
    export_log = Path(os.environ['TEMP'])/'videodownloader_disa_aktarma.txt'
    if export_log.exists():
        print(export_log.read_text(errors='replace')[-700:])

# Start the real previous build with its update already downloaded.
old = work / 'VideoDownloader.exe'
old.write_bytes(sp.check_output(['git','show','v6.2.3:VideoDownloader.exe']))
assert hashlib.sha256(old.read_bytes()).hexdigest() == json.loads(
    (root/'tests/inventory-6.2.3.json').read_text())['files'][0]['sha256']
candidate = work / 'VideoDownloader 6.2.4.exe'
# Fetch the exact candidate through the public update host. The running 6.2.3
# still points at main, so stage the verified bytes in its normal pending state.
base = f"https://raw.githubusercontent.com/{os.environ['GITHUB_REPOSITORY']}/{os.environ['GITHUB_SHA']}/guncelleme/"
for name in ('surum.txt', 'app.exe'):
    expected = sp.check_output(['git', 'show', 'HEAD:guncelleme/' + name])
    with urlopen(base + name, timeout=45) as response:
        assert response.status == 200 and response.geturl().startswith('https://')
        data = response.read(len(expected) + 1)
    assert data == expected, name
    if name == 'app.exe':
        candidate.write_bytes(data)
    print('PASS update host', name, hashlib.sha256(data).hexdigest())
ini.write_text(settings + f'GuncellemeHazir={candidate}\nGuncellemeSurum=60204\n',encoding='utf-16')
assert sp.run([old],cwd=work,timeout=45).returncode == 0
wait_for(window,'production 6.2.4 window')
wait_for(lambda: 'GuncellemeHazir=' not in ini.read_text(encoding='utf-16'), 'pending state cleared')
assert downloaded.exists() and 'DenoKur2=0' in ini.read_text(encoding='utf-16')
hwnd = window()
pid = ctypes.c_ulong()
user.GetWindowThreadProcessId(ctypes.c_void_p(hwnd),ctypes.byref(pid))
image = sp.check_output(['powershell','-NoProfile','-Command',f'(Get-Process -Id {pid.value}).Path'],text=True).strip()
assert Path(image) == candidate, image
print('PASS 6.2.3 to 6.2.4 and saved settings')
close_window('VideoDownloaderWnd')
