"""Run the production sizing, download and image validation helpers offline."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / 'src'


def helper(file, signature):
    text = (root/file).read_text(encoding='utf8')
    start = text.index(signature)
    return text[start:text.index('\n}', start)+2] + '\n'


code = r'''
#define _GNU_SOURCE
#include <wchar.h>
#include <math.h>
#include <assert.h>
#include <stdlib.h>
typedef int BOOL;
typedef unsigned int UINT;
typedef unsigned long long ULONGLONG;
enum { FALSE, TRUE };
#define _wcsicmp wcscasecmp
#define _wcsnicmp wcsncasecmp
#define ARRAYSIZE(x) (sizeof(x)/sizeof((x)[0]))
'''
for file, prefix in [('images.h', '#define PIC_MAX_'), ('upscale.c', '#define CHUNK ')]:
    code += ''.join(line+'\n' for line in (root/file).read_text(encoding='utf8').splitlines() if line.startswith(prefix))
for file, name in [('page_capture.c','static double Attribute('),('page_capture.c','static BOOL PageClip('),
                   ('imaging.c','BOOL PictureSupported('),('imaging.c','static BOOL Dimensions('),
                   ('upscale.c','static int BatchFrames('), ('download.c','static BOOL IsYouTube('),
                   ('download.c','static int YouTubeList('),('download.c','static wchar_t *FirstWebLink('),
                   ('download.c','static BOOL ConnectionError(')]:
    code += helper(file,name)
code += r'''
int main(void) {
    wchar_t clip[320];
    assert(PageClip(L"{\"cssContentSize\":{\"width\":1099.5,\"height\":3500}}",clip,320));
    assert(wcsstr(clip,L"\"captureBeyondViewport\":true") && wcsstr(clip,L"\"height\":3500"));
    assert(wcsstr(clip,L"\"width\":1100") && wcsstr(clip,L"\"scale\":1.00000000"));
    assert(PageClip(L"{\"contentSize\":{\"width\":1200,\"height\":64000}}",clip,320));
    assert(wcsstr(clip,L"\"scale\":0.50000000"));
    assert(PageClip(L"{\"contentSize\":{\"width\":2400,\"height\":64000},\"cssContentSize\":{\"width\":1200,\"height\":32000}}",clip,320));
    assert(wcsstr(clip,L"\"height\":32000") && wcsstr(clip,L"\"scale\":0.50000000"));
    assert(!PageClip(L"{\"cssContentSize\":{\"width\":-4,\"height\":9}}",clip,320));
    assert(!PageClip(L"{\"cssContentSize\":{\"width\":4},\"other\":{\"height\":42}}",clip,320));
    assert(!PageClip(L"{\"cssContentSize\":{\"width\":40,\"height\":9000000}}",clip,320));
    assert(PictureSupported(L"İstanbul.2025.PNG") && PictureSupported(L"image.jpeg"));
    assert(!PictureSupported(L"image.jpg.exe") && !PictureSupported(L"notes"));
    assert(Dimensions(8000,8000) && !Dimensions(8001,8000) && !Dimensions(0,1) && !Dimensions(1,32761));
    ULONGLONG gb=1ULL<<30;
    assert(BatchFrames(1280,720,4,gb,gb*30)<BatchFrames(1280,720,4,gb*8,gb*30));
    assert(BatchFrames(1280,720,2,gb*8,gb*30)==CHUNK);
    assert(BatchFrames(1920,1080,4,gb,1)==0 && BatchFrames(-1,720,4,gb,gb)==0);
    assert(IsYouTube(L"https://M.YouTube.com/watch?v=x") && IsYouTube(L"https://youtu.be/x"));
    assert(IsYouTube(L"https://youtube.com.:443/playlist?list=XX"));
    assert(!IsYouTube(L"https://youtube.com:foo@other.org/"));
    assert(YouTubeList(L"https://youtube.com/playlist?si=b&list=PL12")==2);
    assert(YouTubeList(L"https://youtube.com/playlist/?list=A#video")==2);
    assert(YouTubeList(L"https://youtu.be/123?list=PL2&index=1")==1);
    assert(!YouTubeList(L"https://youtube.com/watch?v=x&blacklist=abc"));
    assert(!YouTubeList(L"https://youtube.com/watch?v=x&list=&feature=share"));
    assert(!YouTubeList(L"https://youtube.com/watch?v=x#&list=PL2"));
    wchar_t msg[]=L"video HTTP://example.org/a?next=https://example.org/b";
    assert(FirstWebLink(msg)==msg+6);
    assert(!IsYouTube(L"https://other.org/?next=https://youtube.com/v") && !IsYouTube(L"https://notyoutube.com/"));
    assert(!IsYouTube(L"https://vimeo.com/1234") && !IsYouTube(L"https://www.twitch.tv/channel"));
    assert(ConnectionError(L"getaddrinfo failed") && ConnectionError(L"connection reset by peer"));
    assert(ConnectionError(L"could not resolve host") && ConnectionError(L"read timed out"));
    assert(!ConnectionError(L"http error 404") && !ConnectionError(L"login required"));
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = str(Path(tmp)/'checks')
    flags = ['-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'] if os.getenv('VD_SANITIZE') else []
    subprocess.run(['cc','-std=c11',*flags,'-x','c','-','-lm','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Page sizing, image limits, AI batches, site recognition and network failures passed')
