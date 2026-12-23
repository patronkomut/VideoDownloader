#!/bin/sh
# VideoDownloader derleme betiği (Linux/macOS/Windows üzerinde zig ile Windows için derler)
# Gereken: Python 3 ve ziglang paketi  ->  pip install ziglang
# Kullanım:
#   sh derle.sh                 -> app.exe (yalnızca program, araç paketi olmadan)
#   sh derle.sh test            -> test derlemesi (-DVD_TEST, uzaktan test komutları açık)
#   sh derle.sh paket payload.zip "VideoDownloader.exe"
#                               -> app.exe + araç paketini tek dosyada birleştirir
set -e
cd "$(dirname "$0")"
EK=""
[ "$1" = "test" ] && EK="-DVD_TEST"
if [ ! -f sqlite/sqlite3.o ]; then
  python3 -m ziglang cc -target x86_64-windows-gnu -O2 -c -o sqlite/sqlite3.o sqlite/sqlite3.c \
    -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_THREADSAFE=1 -DSQLITE_DQS=0 -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_OMIT_DEPRECATED
fi
python3 -m ziglang cc -target x86_64-windows-gnu -O2 -Wall $EK -Wl,--subsystem,windows -I. -o app.exe \
  main.c appearance.c settings.c photos.c imaging.c page_capture.c util.c meta.c player.c library.c order.c queue.c download.c audio.c recorder.c editor.c k4.c guide.c shrink.c login.c pro.c engine.c upscale.c deno.c guncelle.c lang.c hata.c test.c \
  sqlite/sqlite3.o app.rc \
  -luser32 -lgdi32 -lshell32 -lole32 -loleaut32 -ldwmapi -luuid -lws2_32 -lwinmm -lcomdlg32 -lcomctl32 -lwininet -ladvapi32 -lcrypt32 -lwindowscodecs -lmsimg32
echo "app.exe hazır"
if [ "$1" = "paket" ]; then
  python3 araclar/paketle.py app.exe "$2" "$3"
fi
