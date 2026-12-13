# Var olan bir VideoDownloader .exe dosyasının araç paketini alıp yeni derlenmiş app.exe ile birleştirir.
# Araç paketi (yaklaşık 147 MB) her seferinde yeniden aktarılmasın diye testlerde bu yol kullanıldı.
# Kullanım: python3 paket_degistir.py "VideoDownloader 5.1.exe" app.exe "VideoDownloader 5.2.1.exe"
import struct, sys
src, app, dst = sys.argv[1:4]
d = open(src, 'rb').read()
assert d[-8:] == b'YTHZPAYL', 'kaynak dosyada araç paketi yok'
off = struct.unpack('<Q', d[-16:-8])[0]
payload = d[off:-16]
a = open(app, 'rb').read()
open(dst, 'wb').write(a + payload + struct.pack('<Q', len(a)) + b'YTHZPAYL')
print('ok', len(a), len(payload))
