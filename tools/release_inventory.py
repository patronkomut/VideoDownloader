"""Offline release inventory. Inspect PE metadata without executing package contents."""
from pathlib import Path
import hashlib
import io
import json
import re
import struct
import subprocess
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def certificate_table(data):
    require(len(data) >= 64 and data[:2] == b"MZ", "Bad DOS header")
    pe = struct.unpack_from("<I", data, 60)[0]
    require(data[pe:pe+4] == b"PE\0\0" and pe+26 <= len(data), "Bad PE header")
    base = pe+24
    magic = struct.unpack_from("<H", data, base)[0]
    directory = {0x10b: 96, 0x20b: 112}.get(magic)
    require(directory is not None, "Unknown PE format")
    size = struct.unpack_from("<H", data, pe+20)[0]
    require(size >= directory and base+size <= len(data), "Truncated optional header")
    if struct.unpack_from("<I", data, base+directory-4)[0] < 5:
        return False
    require(size >= directory+40, "Missing certificate directory")
    start, length = struct.unpack_from("<II", data, base+directory+32)
    if not start and not length:
        return False
    require(start >= base+size and length >= 8 and start+length <= len(data), "Bad certificate table")
    return True


def payload(folder):
    size, digest, *parts = (folder / "paket.txt").read_text(encoding="utf8").splitlines()
    archive = io.BytesIO()
    for index, row in enumerate(parts, 1):
        token, name, count, expected = row.split()
        require(token == "parca" and name == f"paket.{index:03}", "Unexpected part")
        part = (folder / name).read_bytes()
        require(len(part) == int(count) and sha(part) == expected, name)
        archive.write(part)
    require(size == f"boyut {archive.tell()}" and digest == f"sha {sha(archive.getbuffer())}", "Package mismatch")
    archive.seek(0)
    return archive


def inventory(app, signtool=None, root=ROOT):
    records = []
    def add(name, data):
        embedded = certificate_table(data)
        status = "not_checked"
        if signtool:
            with tempfile.TemporaryDirectory() as tmp:
                target = Path(tmp) / ("component" + Path(name).suffix)
                target.write_bytes(data)
                result = subprocess.run([str(signtool), "verify", "/pa", "/all", str(target)],
                                        capture_output=True)
                status = "verified" if result.returncode == 0 else "unverified"
        records.append(dict(file=name, bytes=len(data), sha256=sha(data),
                            certificate_table=embedded, windows_trust=status))
    add("VideoDownloader.exe", app.read_bytes())
    add("WebView2Loader.dll", (root / "src/wv/WebView2Loader.dll").read_bytes())
    archive = payload(root / "guncelleme")
    with zipfile.ZipFile(archive) as z:
        names = set()
        for member in z.infolist():
            name = member.filename
            require(re.fullmatch(r"[a-zA-Z0-9._-]+", name) and name.lower() not in names, name)
            names.add(name.lower())
            require(member.file_size <= 512*1024*1024, name)
            data = z.read(member)
            if data.startswith(b"MZ") or name.lower().endswith((".exe",".dll")):
                add(name, data)
        require({"yt-dlp.exe","ffmpeg.exe","ffprobe.exe","libmpv-2.dll"} <= names, "Missing core tools")
    return dict(package_sha256=sha(archive.getbuffer()), files=records)


if __name__ == "__main__":
    app = ROOT / "VideoDownloader.exe"
    report = inventory(app)
    meta = (ROOT / "guncelleme/surum.txt").read_text(encoding="utf8").splitlines()
    require(app.read_bytes() == (ROOT / "guncelleme/app.exe").read_bytes(), "Update differs")
    require(meta[1] == f"app {app.stat().st_size} {report['files'][0]['sha256']}", "Manifest mismatch")
    print(json.dumps(dict(release=meta[0].split()[1], **report), indent=2))
