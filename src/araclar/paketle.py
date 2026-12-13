# app.exe ile araç paketini (payload.zip) tek .exe dosyasında birleştirir.
# Dosya düzeni: [app.exe][payload.zip][app.exe uzunluğu: 8 bayt, little-endian][b'YTHZPAYL']
# Program açılınca kendi dosyasının sonundaki imzayı okur, paketi bulur ve
# %LOCALAPPDATA%\VideoDownloader\<sürüm> klasörüne bir kez çıkarır.
import struct, sys
app, payload, out = sys.argv[1:4]
a = open(app, 'rb').read()
p = open(payload, 'rb').read()
open(out, 'wb').write(a + p + struct.pack('<Q', len(a)) + b'YTHZPAYL')
print('yazıldı:', out, len(a) + len(p) + 16, 'bayt')
