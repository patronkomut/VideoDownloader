"""Exercise the C updater with simulated UI, file checks and Windows errors."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / "src/guncelle.c").read_text(encoding="utf8")
def function(name):
    a = src.index({"UpdConsent": "int ", "UpdNextMinutes": "static int ", "UpdFirstDelay": "static UINT "}.get(name, "BOOL ") + name + "(")
    return src[a:src.index("\n}", a)+2]

code = r"""
#include <wchar.h>
#include <assert.h>
typedef int BOOL, DWORD;
typedef unsigned UINT;
#define APP_VERSION L"6.2.3"
#define MB_YESNO 4
#define MB_DEFBUTTON2 256
#define MB_ICONQUESTION 32
#define TRUE 1
#define FALSE 0
#define TR(s) s
#define _snwprintf swprintf
#define _wcsicmp wcscmp
#define ERROR_VIRUS_INFECTED 225
#define ERROR_VIRUS_DELETED 226
#define ERROR_ACCESS_DISABLED_BY_POLICY 1260
#define IDYES 6
enum { UPD_NO, UPD_YES, UPD_DEFER };
static int enabled=1, disabled, hidden, busy, answer, prompted, cleared, blocked, readable=1;
static int style;
static wchar_t U_newVer[]=L"6.2.4", U_note[400]=L"note", digest[65], asked[900];
#define RecBusy() busy
#define DlActiveCount() 0
#define EdBusy() 0
#define g_updating 0
#define IsWindowVisible(h) (!hidden)
#define IsIconic(h) 0
#define IsWindowEnabled(h) (!disabled)
#define GetSettingInt(...) enabled
#define SetStatusText(s) ((void)0)
static int Msg(void *w, const wchar_t *text, int flags) { (void)w; prompted++; style=flags; wcsncpy(asked,text,899); return answer; }
#define MB_ICONWARNING 48
#define SaveSetting(...) (cleared++)
#define SacEngel(code,rc) ((code)==4551)
#define SacGoster() (blocked++)
#define GetPrivateProfileStringW(a,b,c,out,n,d) (wcscpy(out,digest),wcslen(out))
#define Sha256File(...) readable
#define MultiByteToWideChar(a,b,c,d,out,e) (wmemset(out,L'a',64),out[64]=0,65)
"""
code += "".join(l + "\n" for l in src.splitlines() if l.startswith("#define UPD_") and "L\"" not in l)
code += "\n".join(function(n) for n in ["UpdCanPrompt","UpdConsent","UpdNextMinutes","UpdFirstDelay","PendingIntact","UpdateBlocked"])
code += r"""
int main(void) {
    hidden=1; answer=IDYES;
    assert(UpdConsent(0)==UPD_DEFER && !prompted);
    hidden=0; busy=1;
    assert(UpdConsent(0)==UPD_DEFER && !prompted);
    busy=0; disabled=1;
    assert(UpdConsent(0)==UPD_DEFER && !prompted);
    disabled=0; enabled=0;
    assert(UpdConsent(0)==UPD_DEFER && !prompted);
    enabled=1; answer=7;
    assert(UpdConsent(0)==UPD_NO && prompted==1);
    // The question names both versions and the note; an unexpected question defaults to No.
    assert(wcsstr(asked,L"6.2.4") && wcsstr(asked,L"6.2.3") && wcsstr(asked,L"note") && (style&MB_DEFBUTTON2));
    answer=IDYES;
    enabled=0;
    assert(UpdConsent(1)==UPD_YES && prompted==2 && !(style&MB_DEFBUTTON2));
    // A failed check is retried soon, every other result waits for the usual interval.
    assert(UpdNextMinutes(2)==10 && UpdNextMinutes(0)==180 && UpdNextMinutes(1)==180 && UpdNextMinutes(3)==180);
    // Opening the program checks at once unless it was checked minutes ago; a changed clock never blocks it.
    assert(UpdFirstDelay(1000,0,0)==15000 && UpdFirstDelay(1000,970,0)==15000);
    assert(UpdFirstDelay(1000,1000,0)==30*60000 && UpdFirstDelay(1000,990,0)==20*60000);
    assert(UpdFirstDelay(1000,1000,1)==15000 && UpdFirstDelay(1000,2000,0)==15000);
    assert(!PendingIntact(L"file"));
    wmemset(digest,L'a',64);
    assert(PendingIntact(L"file"));
    digest[0]=L'b';
    assert(!PendingIntact(L"file"));
    digest[0]=L'a'; readable=0;
    assert(!PendingIntact(L"file") && cleared==3);
    assert(!UpdateBlocked(5));
    assert(UpdateBlocked(225) && UpdateBlocked(226) && UpdateBlocked(4551) && UpdateBlocked(1260));
    assert(blocked==4 && cleared==7);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe = str(Path(d) / "test")
    subprocess.run(["cc","-std=c11","-x","c","-","-o",exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print("Update consent, digest and blocked-launch tests passed")
