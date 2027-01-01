"""Run only in an ephemeral GitHub-hosted Windows profile. No test build is uploaded."""
import shutil
import ctypes
from functools import partial
import hashlib
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
import re
from pathlib import Path
from urllib.request import urlopen
import subprocess as sp
import sys
import struct
from threading import Thread
import time
import xml.etree.ElementTree as ET

if os.name != 'nt' or os.getenv('GITHUB_ACTIONS') != 'true' or os.getenv('RUNNER_ENVIRONMENT') != 'github-hosted':
    raise SystemExit("Requires a disposable GitHub-hosted Windows runner")
sys.stdout.reconfigure(encoding='utf-8', errors='backslashreplace')
root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root / 'tools'))
from release_inventory import payload
from release_versions import current_version, inventory, previous_release, version_number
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
settings = (f'[Ayarlar]\nDil=en\nKlasorAdlari=en\nDenoKur2=0\nOtoGuncelle=0\nHataRaporu=2\nEditorMotor=0\n'
            f'KayitKucult=0\nKayitSonraKucult=0\nIndirmeKlasoru={incoming}\nKayitKlasoru={recordings}\n')
ini.write_text(settings, encoding='utf-16')
downloads = Path.home() / 'Downloads'
downloads.mkdir(exist_ok=True)
log = downloads / 'vd_test_log.txt'
command = downloads / 'vd_test_cmd.txt'
assert not command.exists() and not log.exists()
user = ctypes.WinDLL('user32')
user.FindWindowW.restype = ctypes.c_void_p
user.FindWindowExW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_wchar_p]
user.FindWindowExW.restype = ctypes.c_void_p
user.SendMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_void_p]
user.GetDlgItemTextW.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_wchar_p, ctypes.c_int]
user.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
user.GetDlgItem.argtypes = [ctypes.c_void_p, ctypes.c_int]
user.GetDlgItem.restype = ctypes.c_void_p
user.GetWindowRect.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
user.GetDC.argtypes = [ctypes.c_void_p]
user.GetDC.restype = ctypes.c_void_p
user.ReleaseDC.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
gdi = ctypes.WinDLL('gdi32')
gdi.GetPixel.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
gdi.GetPixel.restype = ctypes.c_uint
user.IsWindowEnabled.argtypes = [ctypes.c_void_p]
user.IsWindowVisible.argtypes = [ctypes.c_void_p]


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


def dark_menu(command_id, label):
    """Open a popup menu with a button command, check that it is drawn dark and close it again."""
    assert user.PostMessageW(window(), 0x111, command_id, 0)
    menu = wait_for(lambda: window('#32768'), label, 20)
    time.sleep(1)
    area = (ctypes.c_long*4)()
    assert user.GetWindowRect(menu, area)
    screen = user.GetDC(None)
    colors = [gdi.GetPixel(screen, area[0]+6, y) for y in range(area[1]+6, area[3]-6, 4)]
    user.ReleaseDC(None, screen)
    bright = sum(max(c & 255, c >> 8 & 255, c >> 16 & 255) > 128 for c in colors)
    assert user.PostMessageW(window(), 0x1F, 0, 0)   # WM_CANCELMODE
    wait_for(lambda: not window('#32768'), 'closed '+label, 20)
    assert colors and bright*4 < len(colors), [hex(c) for c in colors]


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
version = current_version(root)
previous = previous_release(root)
snapshot = inventory(root, version)
print('Testing', previous, '->', version)
exe = root / 'VideoDownloader.exe'
assert exe.read_bytes() == (root / 'guncelleme/app.exe').read_bytes()
assert 'vd_test_cmd.txt'.encode('utf-16le') not in exe.read_bytes()
autosave = profile / 'editor_projesi.txt.test'
videos = sp.check_output(['powershell', '-NoProfile', '-Command',
                          "[Environment]::GetFolderPath('MyVideos')"], text=True).strip()
assert videos
edited = Path(videos) / 'VideoDownloader' / 'Edited'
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
    queue = profile/'queue.dat'
    for i,backup in enumerate(['queue.dat.bak','queue.dat.1.bak']):
        queue.write_bytes(bytes([i])*9)
        send('QUEUEBAD','QUEUE rejected')
        assert not queue.exists() and (profile/backup).read_bytes()==bytes([i])*9
    assert (profile/'queue.dat.bak').read_bytes()==bytes(9)
    send('QUEUEPAGE','QUEUE page restored twice')
    assert not queue.exists()
    send('QUEUE','QUEUE restored')
    assert b'queue-secret' not in queue.read_bytes() and 'queue-secret'.encode('utf-16le') not in queue.read_bytes()
    send('CLEARQUEUE','QUEUE cleared')
    assert not queue.exists()
    for theme in [2001, 2002, 2000]:
        send(f'APPEAR {theme}', 'APPEAR ok')
        assert f'Tema={theme-2000}' in ini.read_text(encoding='utf-16')
    send('APPEAR 2014', 'APPEAR ok')
    assert not user.IsWindowVisible(user.GetDlgItem(window(),505))
    send('APPEAR 2020', 'APPEAR ok')
    assert user.IsWindowVisible(user.GetDlgItem(window(),505))
    # Every settings page opens, and popup menus follow the dark theme.
    for page in range(5):
        send(f'SETTINGS {page}')
        assert not user.IsWindowVisible(user.GetDlgItem(window(),505))
    send('SEC 0')
    dark_menu(506, 'download options menu')
    fixture = media/'sample.mp4'
    sp.run([tools/'ffmpeg.exe','-v','error','-f','lavfi','-i','testsrc2=size=640x360:rate=24',
            '-f','lavfi','-i','sine=frequency=440:sample_rate=48000','-t','5','-c:v','libx264',
            '-preset','ultrafast','-pix_fmt','yuv420p','-c:a','aac',fixture],check=True,timeout=45)
    av = {'video','audio'}
    probe(fixture,av,4.9)
    with ThreadingHTTPServer(('127.0.0.1',0),partial(SimpleHTTPRequestHandler,directory=str(media))) as server:
        Thread(target=server.serve_forever,daemon=True).start()
        fixture.rename(media/'hidden.mp4')
        send(f'DL 0 0 3 http://127.0.0.1:{server.server_port}/sample.mp4','DOWNLOAD failed',80)
        assert not list(incoming.glob('*.mp4')) and queue.exists()
        (media/'hidden.mp4').rename(fixture)
        send('RETRY','DOWNLOAD retry')
        downloaded = wait_for(lambda: next(incoming.glob('*.mp4'),None),'local video download',80)
        server.shutdown()
    time.sleep(2)
    probe(downloaded,av,4.9)
    send(f'OPENP {downloaded}')
    wait_for(lambda: window('VDPlayerTest'), 'player window')
    time.sleep(3)
    send('PSUBS', 'PLAYER SUBS count=0')
    close_window('VDPlayerTest')
    # The subtitle button lists embedded tracks instead of silently cycling.
    srt = media/'line.srt'
    srt.write_text('1\n00:00:00,500 --> 00:00:04,000\nHello subtitle\n', encoding='utf-8')
    subbed = work/'subbed.mp4'
    sp.run([tools/'ffmpeg.exe','-v','error','-i',fixture,'-i',srt,'-map','0','-map','1','-c','copy','-c:s','mov_text',
            '-metadata:s:s:0','language=eng',subbed],check=True,timeout=45)
    send(f'OPENP {subbed}')
    wait_for(lambda: window('VDPlayerTest'), 'player window with subtitles')
    time.sleep(3)
    send('PSUBS', 'PLAYER SUBS count=1')
    close_window('VDPlayerTest')
    print('PASS subtitle tracks reported')

    # Two tabs play at once. Releasing one file closes only its own tab.
    send(f'OPENP {downloaded}\nOPENT {subbed}')
    wait_for(lambda: window('VDPlayerTest'), 'player window with tabs')
    time.sleep(3)
    send('PTABS', 'PLAYER TABS count=2 active=1')
    tabs = logs().rsplit('PLAYER TABS', 1)[1].splitlines()[0]
    positions = [float(p) for p in re.findall(r'pos=([\d.]+)', tabs)]
    assert len(positions) == 2 and min(positions) > 0, tabs
    assert 'visible=0] [' in tabs and tabs.endswith('visible=1]'), tabs
    send(f'PRELEASE {downloaded}', 'PRELEASE ok')
    send('PTABS', 'PLAYER TABS count=1 active=0')
    send(f'PRELEASE {subbed}', 'PRELEASE ok')
    wait_for(lambda: not window('VDPlayerTest'), 'last tab closes the player', 20)
    print('PASS simultaneous tabs and per-tab release')

    # "+" opens the library inside the player. The choice plays in that tab and the first tab keeps playing.
    # The last file in the list is used, so a tab that falls back to the first one is caught.
    last = downloaded.with_name('Z last.mp4')
    shutil.copyfile(downloaded, last)
    send('LIBTAB 0\nLIBSORT 1\nLIBDUMP', 'LIB sort=1 rows:')
    send(f'LIBOPEN {last}', 'LIBOPEN ok')
    wait_for(lambda: window('VDPlayerTest'), 'player window for the + button')
    time.sleep(3)
    send('PPLUS')
    time.sleep(3)
    send('PTABS', 'PLAYER TABS count=2 active=1')
    assert logs().rsplit('PLAYER TABS', 1)[1].splitlines()[0].endswith('lib=1 visible=1]')
    send('PLIB -1', 'PLIB ok')
    time.sleep(3)
    send('PTABS', 'PLAYER TABS count=2 active=1')
    tabs = logs().rsplit('PLAYER TABS', 1)[1].splitlines()[0]
    assert tabs.count('chosen=1 lib=0') == 2 and tabs.endswith('visible=1]'), tabs
    # Every + adds a tab, also while another library tab is open, and there is no upper limit.
    for _ in range(12): send('PPLUS')
    time.sleep(2)
    send('PTABS', 'PLAYER TABS count=14 active=13')
    send('PLIB -1', 'PLIB ok')
    time.sleep(3)
    send('PTABS', 'PLAYER TABS count=14 active=13')
    tabs = logs().rsplit('PLAYER TABS', 1)[1].splitlines()[0]
    assert tabs.count('chosen=1 lib=0') == 3 and tabs.count('lib=1') == 11 and tabs.endswith('visible=1]'), tabs
    assert user.PostMessageW(window('VDPlayerTest'), 16, 0, 0)
    wait_for(lambda: not window('VDPlayerTest'), 'player with many tabs closes', 20)
    last.unlink()
    send('LIBSORT 0\nLIBDUMP', 'LIB sort=0 rows:')
    print('PASS + button opens the library in a player tab and plays the choice there, without a tab limit')

    # Test the real WIC and WebView2 paths in the Windows UI.
    images = Path(videos)/'VideoDownloader'/'Images'
    shots = images/'Screenshots'
    send('SEC 1\nPHOTO SCREEN', 'PHOTO preview')
    desktop = next(shots.glob('Screenshot*.png'))
    assert desktop.read_bytes().startswith(b'\x89PNG\r\n\x1a\n')
    send('PHOTO REGION')
    selector = wait_for(lambda: window('VDSel'), 'region picker')
    for m,buttons,x,y in [(0x201,1,70,80), (0x200,1,390,280), (0x202,0,390,280)]:
        assert user.PostMessageW(selector,m,buttons,x | (y << 16))
    area = wait_for(lambda: next((p for p in shots.glob('Screenshot*.png') if p != desktop), None),'regional PNG')
    assert struct.unpack('>II',area.read_bytes()[16:24])==(320,200)
    send('PHOTO ALBUM İstanbul 2026', 'PHOTO ok')
    album = images/'İstanbul 2026'
    for i in range(2):
        send(f'PHOTO ADD {desktop}', 'PHOTO preview')
    assert len(list(album.glob('*.png')))==2
    saved = work/'export.png'
    send(f'PHOTO SAVE {saved}', 'PHOTO ok')
    assert saved.read_bytes()==desktop.read_bytes()
    photo = work/'.örnek.jpeg'
    sp.run([tools/'ffmpeg.exe','-v','error','-i',fixture,'-frames:v','1',photo],check=True,timeout=20)
    send(f'PHOTO ADD {photo}', 'PHOTO preview')
    renamed = work/'copy.jpg'
    send(f'PHOTO SAVE {renamed}', 'PHOTO ok')
    assert (album/photo.name).read_bytes()==photo.read_bytes()==renamed.read_bytes()
    send(f'PHOTO SAVE {saved}', 'PHOTO fail')
    assert saved.read_bytes()==desktop.read_bytes()
    print('PASS dot-prefixed photo, JPEG export and extension mismatch')
    invalid = work/'invalid.png'
    invalid.write_bytes(b'bad')
    send(f'PHOTO ADD {invalid}', 'PHOTO fail')
    assert not (album/invalid.name).exists()
    print('PASS desktop, duplicate names, album, preview, export and corrupt input')
    (media/'tall.html').write_text('<!doctype html><body style="margin:0">'
        '<div style="height:3200px;background:#0000ff"></div>'
        '<div style="height:300px;background:#ff0000"></div>', encoding='utf-8')
    with ThreadingHTTPServer(('127.0.0.1',0),partial(SimpleHTTPRequestHandler,directory=str(media))) as server:
        Thread(target=server.serve_forever,daemon=True).start()
        send('PHOTO PAGE','PAGE ready')
        dialog = window('VDGiris')
        address = user.GetDlgItem(dialog,900)
        done = user.GetDlgItem(dialog,902)
        assert address and done and not user.IsWindowEnabled(done)
        url = f'http://127.0.0.1:{server.server_port}/tall.html'
        assert user.SendMessageW(address,0x000C,0,ctypes.create_unicode_buffer(url))
        assert user.PostMessageW(dialog,0x111,901,0)
        wait_for(lambda: user.IsWindowEnabled(done),'page loaded')
        assert user.PostMessageW(dialog,0x111,902,0)
        wait_for(lambda: not window('VDGiris'),'page saved')
        server.shutdown()
    page = next(shots.glob('Page*.png'))
    width,height = struct.unpack('>II',page.read_bytes()[16:24])
    assert height>=3500, (width,height)
    rgb = sp.check_output([tools/'ffmpeg.exe','-v','error','-i',page,'-pix_fmt','rgb24','-f','rawvideo','-'],timeout=20)
    assert rgb[(width*10+10)*3:][:3]==b'\x00\x00\xff'
    assert rgb[(width*(height-10)+10)*3:][:3]==b'\xff\x00\x00'
    print('PASS full page including offscreen footer', width, height)
    send('SEC 0\nLIBTAB 0','LIBTAB ok')

    # Library: rename, manual order that survives a restart of the list, custom thumbnail and playlist cover.
    vdroot = Path(videos) / 'VideoDownloader'
    for name in ('Alpha', 'Beta', 'Gamma'):
        (incoming/f'{name}.mp4').write_bytes(fixture.read_bytes())
    (incoming/'Beta.en.srt').write_bytes(srt.read_bytes())
    (incoming/'Beta.pt-BR.vtt').write_text('WEBVTT\n', encoding='utf8')
    (incoming/'Beta.notes.txt').write_text('Keep this file', encoding='utf8')
    (incoming/'Beta.2.srt').write_bytes(srt.read_bytes())
    send('LIBTAB 1\nLIBSORT 1\nLIBDUMP', 'LIB sort=1 rows:')
    send(f'LIBMOVE 0 {incoming/"Gamma.mp4"}', 'LIBMOVE ok')
    send('LIBDUMP', 'LIB sort=4 rows: [Gamma]')
    send(f'LIBREN {incoming/"Beta.mp4"}|Delta', 'LIBREN ok')
    assert (incoming/'Delta.mp4').exists() and not (incoming/'Beta.mp4').exists()
    assert (incoming/'Delta.en.srt').exists(), 'subtitle file follows the rename'
    assert (incoming/'Delta.pt-BR.vtt').exists()
    assert (incoming/'Beta.notes.txt').read_text(encoding='utf8') == 'Keep this file'
    assert (incoming/'Beta.2.srt').exists()
    order = (vdroot/'.vd'/'sira.tsv').read_text(encoding='utf-8')
    assert 'delta.mp4' in order and 'beta.mp4' not in order, order
    send('LIBTAB 0\nLIBTAB 1\nLIBDUMP', 'LIB sort=4 rows: [Gamma]')
    # Use the real dialog. File-name sanitizing used to replace the colon with "_".
    send(f'FRAME {incoming/"Alpha.mp4"}')
    dialog = wait_for(lambda: window('VDInput'), 'thumbnail time dialog')
    edit = wait_for(lambda: user.FindWindowExW(dialog, None, 'EDIT', None), 'time field')
    assert user.SendMessageW(edit, 0x00D5, 0, None) == 63  # EM_GETLIMITTEXT
    assert user.SendMessageW(edit, 0x000C, 0, ctypes.create_unicode_buffer('0:01,5'))  # WM_SETTEXT
    assert user.PostMessageW(dialog, 0x0111, 9001, 0)  # WM_COMMAND / ID_IN_OK
    wait_for(lambda: 'FRAME ok' in logs(), 'thumbnail from minute:second input')
    print('PASS rename, manual order and thumbnail')

    # Download straight into a chosen playlist.
    send('DLDEST Test list', 'DLDEST ok')
    playlist = vdroot/'Playlists'/'Test list'
    (media/'second.mp4').write_bytes(fixture.read_bytes())
    with ThreadingHTTPServer(('127.0.0.1',0),partial(SimpleHTTPRequestHandler,directory=str(media))) as server:
        Thread(target=server.serve_forever,daemon=True).start()
        send(f'DL 0 0 3 http://127.0.0.1:{server.server_port}/second.mp4')
        listed = wait_for(lambda: next(playlist.glob('*.mp4'),None),'download into playlist',80)
        server.shutdown()
    time.sleep(2)
    probe(listed,av,4.9)
    send(f'THUMB {listed}|1', 'THUMB ok')
    send(f'COVER {playlist}|{listed}', 'COVER ok')
    send(f'LIBTAB 3\nLIBREN {playlist}|Renamed list', 'LIBREN ok')
    assert (vdroot/'Playlists'/'Renamed list'/listed.name).exists()
    assert (vdroot/'Playlists'/'Renamed list'/'.kapak.bmp').exists()
    label = ctypes.create_unicode_buffer(300)
    assert user.GetDlgItemTextW(window(), 505, label, len(label)) and 'Renamed list' in label.value, label.value
    send('LIBTAB 0\nLIBDUMP', 'LIB sort=4 rows:')
    send(f'LIBMOVE 0 {incoming/"Gamma.mp4"}', 'LIBMOVE ok')
    send('LIBDUMP', 'LIB sort=4 rows: [Gamma]')
    send('DLDEST', 'DLDEST ok')
    print('PASS download into playlist, cover and playlist rename')

    # Pasting a link while looking at a playlist downloads into that playlist, without choosing it first.
    renamed = vdroot/'Playlists'/'Renamed list'
    toolbar = lambda: (user.GetDlgItemTextW(window(), 505, label, len(label)), label.value)[1]
    (media/'third.mp4').write_bytes(fixture.read_bytes())
    (media/'fourth.mp4').write_bytes(fixture.read_bytes())
    send(f'LIBTAB 3\nLIBENTER {renamed}', 'LIBENTER ok')
    assert 'Renamed list' in toolbar(), label.value
    with ThreadingHTTPServer(('127.0.0.1',0),partial(SimpleHTTPRequestHandler,directory=str(media))) as server:
        Thread(target=server.serve_forever,daemon=True).start()
        send(f'PASTE http://127.0.0.1:{server.server_port}/third.mp4', 'PASTE ok')
        wait_for(lambda: list(renamed.glob('*third*.mp4')), 'pasted link in the open playlist', 80)
        send('LIBTAB 0', 'LIBTAB ok')
        assert 'Renamed list' not in toolbar(), label.value
        send(f'PASTE http://127.0.0.1:{server.server_port}/fourth.mp4', 'PASTE ok')
        wait_for(lambda: list(incoming.glob('*fourth*.mp4')), 'pasted link outside a playlist', 80)
        assert not list(renamed.glob('*fourth*.mp4'))
        server.shutdown()
    print('PASS pasted link goes to the open playlist')

    # Moving: a song sent to the video folder must stay visible; a file already there keeps its name.
    song = renamed/'Song.mp3'
    sp.run([tools/'ffmpeg.exe','-v','error','-y','-i',fixture,'-vn',song],check=True,timeout=30)
    send(f'LIBTAB 3\nLIBENTER {renamed}', 'LIBENTER ok')
    send(f'LIBTO {song}|{incoming}', 'LIBTO ok')
    assert not song.exists()
    send('LIBTAB 2\nLIBDUMP', '[Song]')
    send(f'LIBTAB 1\nLIBTO {incoming/"Gamma.mp4"}|{incoming}', 'LIBTO ok')
    assert (incoming/'Gamma.mp4').exists() and not (incoming/'Gamma (2).mp4').exists()
    print('PASS moving songs and files already in place')

    # A phone video is stored sideways and turned by a flag; an effect must work without the professional engine.
    upright = work/'upright.mp4'
    sp.run([tools/'ffmpeg.exe','-v','error','-y','-display_rotation','90','-i',fixture,'-c','copy',upright],check=True,timeout=30)
    send(f'SEC 2\nEDCLEAR\nEDADD {upright}\nEDFX 0 3 100\nEDMLT {work/"upright.mlt"}')
    wait_for(lambda: (work/'upright.mlt').exists(), 'upright MLT project')
    profile = ET.parse(work/'upright.mlt').getroot().find('profile')
    assert int(profile.get('height')) > int(profile.get('width')), profile.attrib
    send(f'EDEXP 0 360 0 {work/"grey.mp4"}','dışa aktarma bitti',90)
    rgb = sp.check_output([tools/'ffmpeg.exe','-v','error','-ss','1','-i',work/'grey.mp4','-frames:v','1','-pix_fmt','rgb24','-f','rawvideo','-'],timeout=20)
    assert max(max(rgb[i:i+3])-min(rgb[i:i+3]) for i in range(0,len(rgb)-2,999)) < 24, 'black and white effect'
    print('PASS upright phone video and effect in the basic engine')
    send(f'SEC 2\nEDCLEAR\nEDADD {downloaded}')
    time.sleep(2)
    dark_menu(713, 'editor export menu')   # its command number once collided with a recorder notification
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
    # CMD is logged before dispatch. Wait for the next action to finish so the
    # test never opens a project file during its atomic replacement on Windows.
    # Build a real two-clip project with offline media and a valid second clip.
    # A failed subsequent open must preserve both the timeline and its save mode.
    send(f'EDCLEAR\nEDADD {downloaded}\nEDADD {fixture}\nEDFX 1 1 50\nEDTRIM 1 0.5 4\nEDACTION STATE', 'EDITOR STATE video=2 ')
    wait_for(lambda: autosave.exists() and autosave.read_bytes().count(b'\nV\t') == 2
             and b'0.500\t4.000' in autosave.read_bytes(), 'two saved clips')
    original = autosave.read_bytes()
    source = work/'original.vdproje'
    offline = media/'disconnected.mp4'
    source.write_bytes(original.replace(str(downloaded).encode(), str(offline).encode()))
    assert source.read_bytes() != original
    bad = work/'invalid.vdproje'
    bad.write_bytes(b'VDPROJE\t4\nP\t0\t0\t0\nV\tbogus\n')
    send(f'EDLOAD {source}\nEDLOAD {bad}\nEDTXT Preserve\nEDACTION STATE', 'EDITOR STATE video=1 ')
    def recovered():
        for file in edited.glob('Recovery-*.vdproje'):
            if b'Preserve' in file.read_bytes():
                return file
    recovery = wait_for(recovered, 'separate recovery after missing media and failed open')
    copy = recovery.read_bytes()
    assert copy.count(b'\nV\t') == 1 and str(fixture).encode() in copy
    assert b'0.500\t4.000' in copy and b'\nX\t0\t' in copy
    assert autosave.read_bytes() == original
    assert source.read_bytes() == original.replace(str(downloaded).encode(), str(offline).encode())
    offline.write_bytes(downloaded.read_bytes())
    send(f'EDLOAD {source}\nEDTXT Restored\nEDACTION STATE', 'EDITOR STATE video=2 ')
    wait_for(lambda: b'Restored' in autosave.read_bytes(), 'edits after reconnect')
    assert autosave.read_bytes().count(b'\nV\t') == 2
    assert recovery.read_bytes() == copy
    print('PASS both clips recovered after reconnect')

    # A successful switch creates a history boundary. A failed one must not.
    project_b = work/'project-b.vdproje'
    project_b.write_bytes(original)
    send('EDACTION SELECT\nEDACTION DUP', 'EDITOR DUP video=3 undo=1 redo=0')
    send(f'EDLOAD {project_b}\nEDACTION UNDO\nEDACTION SAVE', 'EDITOR SAVE video=2 undo=0 redo=0')
    saved = project_b.read_bytes()
    assert b'Restored' not in saved and saved.count(b'\nV\t') == 2 and b'\nX\t1\t' in saved
    send('EDACTION SELECT\nEDACTION DUP\nEDACTION UNDO', 'EDITOR UNDO video=2 undo=0 redo=1')
    send(f'EDLOAD {bad}', 'PROJECT rejected')
    send('EDACTION REDO', 'EDITOR REDO video=3 undo=1 redo=0')
    print('PASS project switch, save and failed-open history')

    # Exercise the last valid slot with the real parser, clipboard and UI.
    full = work/'full.vdproje'
    lines = original.splitlines(keepends=True)
    clip = next(line for line in lines if line.startswith(b'V\t0\t'))
    full.write_bytes(b''.join(lines[:3]) + clip*256)
    send(f'EDLOAD {full}', 'PROJECT loaded')
    send('EDACTION SELECT\nEDACTION COPY\nEDACTION DUP\nEDACTION PASTE',
         'EDITOR PASTE video=256 undo=0 redo=0')
    send('EDACTION NEW', 'EDITOR NEW video=0 undo=0 redo=0')
    send(f'EDADD {downloaded}\nEDKFV 1 0 bri 0.2 3\nEDACTION STATE',
         'EDITOR STATE video=1 undo=2 redo=0 lossless=0')
    send('EDACTION UNDO', 'EDITOR UNDO video=1 undo=1 redo=1 lossless=1')
    send('EDFX 0 1 50\nEDACTION STATE', 'EDITOR STATE video=1 undo=1 redo=1 lossless=0')
    snap = work/'snapshot.mp4'
    send(f'EDEXP 0 360 0 {snap}\nEDCLEAR', 'dışa aktarma bitti',90)
    probe(snap,av,4.8)
    print('PASS full timeline, stream-copy limits and export while switching projects')

    previous_shots = set(shots.glob('Screenshot*.png'))
    send('SEC 1\nAUDIO 0 0\nRECASK 1\nREC')
    panel = wait_for(lambda: window('VDRecPanel'), 'recording controls', 60)
    time.sleep(3)
    camera = user.GetDlgItem(panel,682)
    assert camera and user.IsWindowVisible(camera)
    assert user.PostMessageW(camera,0x00F5,0,0)  # BM_CLICK
    wait_for(lambda: set(shots.glob('Screenshot*.png'))-previous_shots,'screenshot during recording')
    time.sleep(3)
    send('PAUSE',timeout=100)
    time.sleep(1)
    send('PAUSE')
    time.sleep(4)
    start = len(logs())
    send('REC')
    dialog = wait_for(lambda: user.FindWindowW('#32770', 'Where should the recording be saved?'),
                      'recording save dialog', 35)
    assert user.PostMessageW(dialog, 16, 0, 0)
    wait_for(lambda: 'REC save paused' in logs()[start:], 'cancel keeps recording paused', 20)
    assert not list(recordings.glob('*.mp4'))
    send('RECASK 0\nREC')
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
old.write_bytes(sp.check_output(['git','show',f'v{previous}:VideoDownloader.exe']))
assert hashlib.sha256(old.read_bytes()).hexdigest() == inventory(root, previous)['files'][0]['sha256']
candidate = work / f'VideoDownloader {version}.exe'
# Stage the verified update in the previous version's normal pending state.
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
digest = hashlib.sha256(candidate.read_bytes()).hexdigest()
assert digest == snapshot['files'][0]['sha256']
ini.write_text(settings + f'GuncellemeHazir={candidate}\nGuncellemeSurum={version_number(version)}\n'
               f'GuncellemeSHA256={digest}\nGuncellemeOnceki={old}\n', encoding='utf-16')
# Start the actual production binary with a temporarily missing media file.
live_project = profile / 'editor_projesi.txt'
offline.unlink()
live_project.write_bytes(source.read_bytes())
assert sp.run([old],cwd=work,timeout=45).returncode == 0
wait_for(window,f'production {version} window')
wait_for(lambda: 'GuncellemeHazir=' not in ini.read_text(encoding='utf-16'), 'pending state cleared')
assert downloaded.exists() and 'DenoKur2=0' in ini.read_text(encoding='utf-16')
hwnd = window()
pid = ctypes.c_ulong()
user.GetWindowThreadProcessId(ctypes.c_void_p(hwnd),ctypes.byref(pid))
image = sp.check_output(['powershell','-NoProfile','-Command',f'(Get-Process -Id {pid.value}).Path'],text=True).strip()
assert Path(image) == candidate, image
print('PASS', previous, 'to', version, 'and saved settings')
kernel = ctypes.WinDLL('kernel32')
kernel.OpenProcess.restype = ctypes.c_void_p
process = kernel.OpenProcess(0x00100000, False, pid.value)  # SYNCHRONIZE
assert process
try:
    close_window('VideoDownloaderWnd')
    assert kernel.WaitForSingleObject(ctypes.c_void_p(process), 25000) == 0
finally:
    kernel.CloseHandle(ctypes.c_void_p(process))
# The startup file is copied once, unchanged. Autosave then keeps the available clip,
# so the next start opens without a warning and later edits are restored.
def backups(data):
    return [file for file in edited.glob('Recovery-*.vdproje') if file.read_bytes() == data]
assert len(backups(source.read_bytes())) == 1
kept = live_project.read_bytes()
assert kept.count(b'\nV\t') == 1 and b'\nX\t0\t' in kept
assert str(offline).encode() not in kept and str(fixture).encode() in kept
print('PASS startup project with missing media copied once and autosave keeps the available clip')

# Also exercise a corrupt startup file and a restored project in production.
for label, data in [('unreadable', bad.read_bytes()), ('restored', original)]:
    earlier = len(backups(data))
    live_project.write_bytes(data)
    live = sp.Popen([candidate], cwd=work)
    try:
        wait_for(window, label + ' startup')
        assert live.poll() is None
        close_window('VideoDownloaderWnd')
        assert live.wait(timeout=25) == 0
    finally:
        if live.poll() is None:
            live.kill()
            live.wait()
    if label == 'unreadable':
        replaced = live_project.read_bytes()
        assert len(backups(data)) == earlier + 1
        assert replaced != data and replaced.startswith(b'VDPROJE\t4\nP\t') and b'\nV\t' not in replaced
        print('PASS unreadable startup project copied once and replaced by an empty autosave')
    else:
        assert live_project.read_bytes() == data and len(backups(data)) == earlier
        print('PASS unchanged', label, 'autosave after shutdown')

# Builds up to 6.2.3 never recorded GuncellemeOnceki. Start the real 6.2.3 with this update
# pending: the new version must still move the file that started it to the Recycle Bin,
# otherwise people keep opening the old build from the same folder.
legacy_dir = work / 'legacy'
legacy_dir.mkdir()
legacy = legacy_dir / 'VideoDownloader.exe'
legacy.write_bytes(sp.check_output(['git', 'show', 'v6.2.3:VideoDownloader.exe']))
fresh = legacy_dir / candidate.name
fresh.write_bytes(candidate.read_bytes())
# A desktop shortcut to the old file follows the update; one to another file is left alone.
def shell(command):
    return sp.check_output(['powershell', '-NoProfile', '-Command', command], text=True, timeout=60).strip()
desktop = Path(shell("[Environment]::GetFolderPath('Desktop')"))
desktop.mkdir(parents=True, exist_ok=True)
shortcuts = {desktop / 'VideoDownloader old.lnk': legacy, desktop / 'VideoDownloader other.lnk': candidate}
def target(link):
    return shell(f"(New-Object -ComObject WScript.Shell).CreateShortcut('{link}').TargetPath")
for link, path in shortcuts.items():
    shell(f"$s = (New-Object -ComObject WScript.Shell).CreateShortcut('{link}'); $s.TargetPath = '{path}'; $s.Save()")
    assert target(link) == str(path), link
ini.write_text(settings + f'GuncellemeHazir={fresh}\nGuncellemeSurum={version_number(version)}\n', encoding='utf-16')
assert sp.run([legacy], cwd=legacy_dir, timeout=45).returncode == 0
wait_for(window, f'6.2.3 opened {version}')
wait_for(lambda: 'GuncellemeHazir=' not in ini.read_text(encoding='utf-16'), 'pending state from 6.2.3 cleared')
wait_for(lambda: not legacy.exists(), '6.2.3 executable moved to the Recycle Bin', 45)
wait_for(lambda: target(desktop / 'VideoDownloader old.lnk') == str(fresh), 'desktop shortcut opens the new version', 30)
assert target(desktop / 'VideoDownloader other.lnk') == str(candidate) and fresh.exists()
close_window('VideoDownloaderWnd')
for link in shortcuts:
    link.unlink()
print('PASS update started by 6.2.3 removes the old executable and keeps its desktop shortcut working')

# The whole update as a person sees it: this program with a lower version number finds the release,
# asks once, downloads it, closes and reopens by itself. Nothing is prepared in the settings.
older_dir = work / 'older'
older_dir.mkdir()
older = older_dir / 'VideoDownloader.exe'
shutil.copyfile(Path(os.environ['RUNNER_TEMP']) / 'older' / 'app.exe', older)
updated = older_dir / candidate.name
def image_of(handle):
    owner = ctypes.c_ulong()
    user.GetWindowThreadProcessId(ctypes.c_void_p(handle), ctypes.byref(owner))
    return shell(f'(Get-Process -Id {owner.value} -ErrorAction SilentlyContinue).Path')
ini.write_text(settings.replace('OtoGuncelle=0', 'OtoGuncelle=1') + f'YtdlpGuncellemeGunu={int(time.time() // 86400) + 134774}\n',
               encoding='utf-16')
started = time.monotonic()
running = sp.Popen([older], cwd=older_dir)
question = wait_for(lambda: user.FindWindowW('#32770', 'VideoDownloader'), 'update question appears by itself', 90)
print('Question after', round(time.monotonic() - started), 's')
body = ctypes.create_unicode_buffer(2000)
user.GetDlgItemTextW(question, 0xFFFF, body, len(body))
assert version in body.value and '1.0.0' in body.value, body.value
assert user.PostMessageW(question, 0x0111, 6, 0)  # IDYES
assert running.wait(timeout=150) == 0
wait_for(window, 'new version opened without a second question', 60)
assert Path(image_of(window())) == updated and hashlib.sha256(updated.read_bytes()).hexdigest() == digest
assert not user.FindWindowW('#32770', 'VideoDownloader')
wait_for(lambda: not older.exists(), 'old executable removed after the update', 45)
def leftovers():
    return [k for k in ('GuncellemeHazir', 'GuncellemeOnay', 'GuncellemeSil') if k + '=' in ini.read_text(encoding='utf-16')]
wait_for(lambda: not leftovers(), 'update state cleared', 20)
assert [p.name for p in older_dir.iterdir()] == [updated.name]
print('PASS complete update from one answer in', round(time.monotonic() - started), 's')
close_window('VideoDownloaderWnd')

# Opening the new file while an older copy is still running closes the older copy and opens the new one.
ini.write_text(settings, encoding='utf-16')
time.sleep(3)
stale = older_dir / 'VideoDownloader.exe'
stale.write_bytes(sp.check_output(['git', 'show', f'v{previous}:VideoDownloader.exe']))
first = sp.Popen([stale], cwd=older_dir)
wait_for(window, f'{previous} window')
time.sleep(4)
second = sp.Popen([updated], cwd=older_dir)
assert first.wait(timeout=45) == 0
wait_for(lambda: window() and Path(image_of(window())) == updated, f'{version} replaced the running {previous}', 45)
# Opening it again shortly after closing waits for the old process instead of doing nothing.
assert user.PostMessageW(window(), 16, 0, 0)
third = sp.Popen([updated], cwd=older_dir)
second.wait(timeout=45)
wait_for(window, 'reopened while the previous window was closing', 45)
assert third.poll() is None
# A further copy only brings the open window forward.
assert sp.run([updated], cwd=older_dir, timeout=45).returncode == 0 and third.poll() is None
close_window('VideoDownloaderWnd')
assert third.wait(timeout=25) == 0
print('PASS older, closing and repeated copies')
