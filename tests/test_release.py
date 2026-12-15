"""Run with python3 tests/test_release.py and a C compiler on PATH."""
import hashlib
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
src = root / "src"
def section(file, start, end):
    source = (src / file).read_text(encoding="utf8")
    a = source.index(start)
    return source[a:source.index(end, a)]

# Compile the production decision functions against fault-injecting Win32 stubs.
code = r"""
#include <wchar.h>
#include <assert.h>
typedef int BOOL, HANDLE;
typedef unsigned int DWORD;
#define FALSE 0
#define TRUE 1
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE (-1)
static int fail, replaced, removed, flags;
#define MOVEFILE_WRITE_THROUGH 8
#define MOVEFILE_REPLACE_EXISTING 1
#define GetFullPathNameW(path,cap,dir,name) (*(name)=(dir), 3)
#define GetTempFileNameW(...) (fail!=1)
#define CreateFileW(...) (fail==2?-1:1)
#define WriteFile(f,line,n,w,x) (*(w)=(n)-(fail==3),fail!=4)
#define FlushFileBuffers(f) (fail!=5)
#define CloseHandle(f) (fail!=6)
#define MoveFileExW(a,b,f) (flags=(f),replaced=(fail!=7))
#define DeleteFileW(...) (removed=1)
"""
code += section("editor_project.h", "static BOOL WriteProjectLine(", "static BOOL SerializeProject(")
code += 'static BOOL SerializeProject(HANDLE f) { return WriteProjectLine(f,"abc",3); }\n'
code += section("editor_project.h", "static BOOL WriteProject(", "static BOOL ProjectFrame(")
code += section("download.c", "static BOOL DownloadSucceeded(", "// The UI owns the Job")
code += r"""
int main(void) {
    for (fail=0; fail<=7; fail++) {
        replaced=removed=0;
        assert(WriteProject(L"file",TRUE) == (fail==0));
        assert(replaced == (fail==0));
        assert(removed == (fail>=2));
    }
    fail=0;
    assert(WriteProject(L"file",TRUE) && flags==9);
    assert(WriteProject(L"copy",FALSE) && flags==8);
    assert(!WriteProject(L"",TRUE));
    assert(!WriteProjectLine(0,"",-1));
    assert(!WriteProjectLine(0,"",8192));
    for (int exited=0; exited<2; exited++)
        for (int err=0; err<2; err++)
            for (int rc=0; rc<2; rc++)
                assert(DownloadSucceeded(exited,rc,err?L"ERROR":L"") == (exited && !err && !rc));
}
"""
with tempfile.TemporaryDirectory() as d:
    exe = str(Path(d) / "check")
    subprocess.run(["cc", "-std=c11", "-x", "c", "-", "-o", exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True)
print("Save and download checks passed")
manifest = (root / "guncelleme/surum.txt").read_text().splitlines()
version = manifest[0].split()[1]
assert f'APP_VERSION L"{version}"' in (src / "common.h").read_text()
exe = (root / "VideoDownloader.exe").read_bytes()
assert exe == (root / "guncelleme/app.exe").read_bytes()
assert manifest[1] == f"app {len(exe)} {hashlib.sha256(exe).hexdigest()}"
assert version.encode("utf-16le") in exe
assert "vd_test_cmd.txt".encode("utf-16le") not in exe
metadata = (src / "app.rc").read_text(encoding="utf8")
for field in ("FILEVERSION", "PRODUCTVERSION"):
    assert f"{field} {version.replace('.', ',')},0" in metadata
for field in ("FileVersion", "ProductVersion"):
    assert f'VALUE "{field}", "{version}"' in metadata
identity = f'name="VideoDownloader" version="{version}.0"'
assert identity in (src / "app.manifest").read_text(encoding="utf8")
assert identity.encode() in exe
print("Release files and version verified", version)
