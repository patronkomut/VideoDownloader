"""Exercise the C updater with simulated UI, file checks and Windows errors."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / "src/guncelle.c").read_text(encoding="utf8")
def function(name):
    a = src.index("BOOL " + name + "(")
    return src[a:src.index("\n}", a)+2]

code = r"""
#include <wchar.h>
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
static int hidden, busy, answer, prompted, cleared, blocked, readable=1;
static wchar_t U_newVer[]=L"6.2.4", digest[65];
#define RecBusy() busy
#define DlActiveCount() 0
#define EdBusy() 0
#define g_updating 0
#define IsWindowVisible(h) (!hidden)
#define IsIconic(h) 0
#define SetStatusText(s) ((void)0)
#define Msg(...) (prompted++,answer)
#define SaveSetting(...) (cleared++)
#define SacEngel(code,rc) ((code)==4551)
#define SacGoster() (blocked++)
#define GetPrivateProfileStringW(a,b,c,out,n,d) (wcscpy(out,digest),wcslen(out))
#define Sha256File(...) readable
#define MultiByteToWideChar(a,b,c,d,out,e) (wmemset(out,L'a',64),out[64]=0,65)
"""
code += "\n".join(function(n) for n in ["UpdConsent","PendingIntact","UpdateBlocked"])
code += r"""
int main(void) {
    hidden=1; answer=IDYES;
    assert(!UpdConsent(0) && !prompted);
    hidden=0; busy=1;
    assert(!UpdConsent(0) && !prompted);
    busy=0; answer=7;
    assert(!UpdConsent(0) && prompted==1);
    answer=IDYES;
    assert(UpdConsent(1) && prompted==2);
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
