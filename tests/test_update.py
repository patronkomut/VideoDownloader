"""Exercise the C updater with simulated UI, file checks and Windows errors."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / "src/guncelle.c").read_text(encoding="utf8")
def function(name):
    a = src.index(("int " if name in {"UpdConsent", "VerNum"} else "BOOL ") + name + "(")
    return src[a:src.index("\n}", a)+2]

code = r"""
#include <wchar.h>
#include <string.h>
#include <assert.h>
typedef int BOOL, DWORD;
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
static wchar_t U_newVer[]=L"6.2.4", digest[65];
#define RecBusy() busy
#define DlActiveCount() 0
#define EdBusy() 0
#define g_updating 0
#define IsWindowVisible(h) (!hidden)
#define IsIconic(h) 0
#define IsWindowEnabled(h) (!disabled)
#define GetSettingInt(...) enabled
#define SetStatusText(s) ((void)0)
#define Msg(...) (prompted++,answer)
#define SaveSetting(...) (cleared++)
#define SacEngel(code,rc) ((code)==4551)
#define SacGoster() (blocked++)
#define GetPrivateProfileStringW(a,b,c,out,n,d) (wcscpy(out,digest),wcslen(out))
#define Sha256File(...) readable
#define MultiByteToWideChar(a,b,c,d,out,e) (wmemset(out,L'a',64),out[64]=0,65)
"""
code += "\n".join(function(n) for n in ["VerNum","ParseAppEntry","UpdCanPrompt","UpdCountsForDay","UpdConsent","PendingIntact","UpdateBlocked"])
code += r"""
int main(void) {
    assert(VerNum(L"6.2.10")==60210 && VerNum(L"6.2.9")<VerNum(L"6.2.10"));
    assert(VerNum(L"")<0 && VerNum(L"6.2")<0 && VerNum(L"6..1")<0);
    assert(VerNum(L"6.2.100")<0 && VerNum(L"6.2.10x")<0 && VerNum(L"6.-2.1")<0);
    char sha[65], entry[128]="3439616 ";
    long long bytes=0;
    memset(entry+8,'a',64);
    assert(ParseAppEntry(entry,&bytes,sha) && bytes==3439616 && strlen(sha)==64);
    entry[72]='a'; assert(!ParseAppEntry(entry,&bytes,sha));
    entry[72]=0; entry[8]='z'; assert(!ParseAppEntry(entry,&bytes,sha));
    entry[8]='b'; entry[71]=0; assert(!ParseAppEntry(entry,&bytes,sha));
    assert(!ParseAppEntry("999999999999999999999999 sha",&bytes,sha));
    assert(!ParseAppEntry("0 -",&bytes,sha));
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
    answer=IDYES;
    enabled=0;
    assert(UpdConsent(1)==UPD_YES && prompted==2);
    assert(UpdCountsForDay(0) && UpdCountsForDay(1) && UpdCountsForDay(3));
    assert(!UpdCountsForDay(2) && !UpdCountsForDay(4));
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
