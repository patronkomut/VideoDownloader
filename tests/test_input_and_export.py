"""Check clipboard links, capture settings and publishing completed exports."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / 'src'


def function(file, sig):
    source = (root/file).read_text(encoding='utf8')
    a = source.index(sig + '(')
    return source[a:source.index('\n}', a)+2] + '\n'


code = r'''
#define _GNU_SOURCE
#include <wchar.h>
#include <string.h>
#include <assert.h>
typedef int BOOL, DWORD;
enum { FALSE, TRUE, MOVEFILE_WRITE_THROUGH=8 };
#define _wcsnicmp wcsncasecmp
static int method, cap, codec, R_method=-1, R_cap=-1, R_codec=-1;
static int GetSettingInt(const wchar_t *k, int d) { return (!wcscmp(k,L"KayitYontemSurum") ? 6 : !wcscmp(k,L"KayitYontem") ? method : !wcscmp(k,L"KayitYakalama") ? cap : codec); }
static int nonempty, collision, deleted, moved;
#define ExportHasData(path) nonempty
static BOOL MoveFileExW(const wchar_t *src, const wchar_t *dst, int flags) {
    assert(!wcscmp(src,L"stage") && !wcscmp(dst,L"final") && flags==8);
    ++moved;
    return !collision;
}
static void DeleteFileW(const wchar_t *p) { assert(!wcscmp(p,L"stage")); ++deleted; }
'''
for name in ('IsYouTube', 'HasPlaylistId', 'IsPlaylistPage', 'ClipboardUrl'):
    code += function('download.c', 'static BOOL ' + name)
code += function('recorder.c', 'static int RecordingFps')
code += function('recorder.c', 'static void LoadCaptureMethod')
code += function('editor.c', 'static DWORD FinishExportFile')
code += r'''
int main(void) {
    const wchar_t *playlist=L"HTTPS://M.YouTube.com:443/playlist?si=123&list=PL123";
    assert(IsYouTube(playlist) && HasPlaylistId(playlist) && IsPlaylistPage(playlist));
    assert(IsYouTube(L"https://youtu.be/item?list=A"));
    assert(!IsYouTube(L"https://notyoutube.com/watch?v=1"));
    assert(!IsYouTube(L"https://example.com/redirect?u=https://youtube.com/"));
    assert(!IsPlaylistPage(L"https://youtube.com/watch?v=video&list=playlist"));
    assert(!HasPlaylistId(L"https://youtube.com/watch?playlist=1#&list=extra"));
    assert(!HasPlaylistId(L"https://youtube.com/watch?list=&t=5"));
    assert(HasPlaylistId(L"https://youtube.com/watch?list=abc#t=1"));
    wchar_t url[2048];
    assert(ClipboardUrl(L"Video <HTTPS://youtu.be/video> text",url,2048));
    assert(!wcscmp(url,L"HTTPS://youtu.be/video"));
    assert(ClipboardUrl(L"Youtu.be/first",url,2048) && !wcscmp(url,L"https://Youtu.be/first"));
    assert(ClipboardUrl(L"http://example.com/first https://example.com/second",url,2048));
    assert(!wcscmp(url,L"http://example.com/first"));
    assert(!ClipboardUrl(L"https://example.com/",url,8));
    assert(!ClipboardUrl(L"no link",url,2048));
    assert(RecordingFps(120)==120 && RecordingFps(0)==30 && RecordingFps(-1)==30);
    method=1; cap=0; codec=99; LoadCaptureMethod(); assert(R_method==-1);
    cap=-1; codec=1; LoadCaptureMethod(); assert(R_method==-1);
    method=2; cap=1; codec=2; LoadCaptureMethod(); assert(R_method==-1);
    method=1; LoadCaptureMethod(); assert(R_method==1 && R_codec==2 && R_cap==1);
    for(nonempty=0;nonempty<=1;nonempty++) for(collision=0;collision<=1;collision++)
    for(int error=0;error<4;error++) for(int cancel=0;cancel<=1;cancel++) {
        moved=deleted=0;
        int result=FinishExportFile(L"stage",L"final",error,cancel);
        int publish=nonempty && !error && !cancel;
        assert(moved==publish && deleted==(!publish || collision));
        assert((result==0)==(publish && !collision));
        if(cancel) assert(result==2);
        else if(error) assert(result==error);
    }
}
'''
with tempfile.TemporaryDirectory() as folder:
    exe = str(Path(folder)/'checks')
    subprocess.run(['cc','-std=c11','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Clipboard, playlist, capture settings and export failure cases passed')
