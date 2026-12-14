"""Combine a Windows app and its tools into the legacy portable package."""
import argparse
import io
import os
from pathlib import Path
import struct
import tempfile
import zipfile

TRAILER = struct.Struct("<Q8s")
MAGIC = b"YTHZPAYL"
REQUIRED = {"ffmpeg.exe", "ffprobe.exe", "libmpv-2.dll", "yt-dlp.exe"}


def previous_payload(source):
    data = source.read_bytes()
    if len(data) <= TRAILER.size or not data.startswith(b"MZ"):
        raise ValueError("Invalid package header")
    offset, magic = TRAILER.unpack_from(data, len(data) - TRAILER.size)
    if magic != MAGIC or not 2 <= offset < len(data) - TRAILER.size:
        raise ValueError("Invalid package trailer")
    return data[offset:-TRAILER.size]


def build(app, source, output, *, reuse=False):
    if output.resolve() in (app.resolve(), source.resolve()):
        raise ValueError("Output must be separate from both inputs")
    binary = app.read_bytes()
    if not binary.startswith(b"MZ") or binary.endswith(MAGIC):
        raise ValueError("Expected a standalone Windows app")
    payload = previous_payload(source) if reuse else source.read_bytes()
    if not payload.startswith(b"PK\x03\x04"):
        raise ValueError("Expected a ZIP payload")
    with zipfile.ZipFile(io.BytesIO(payload)) as archive:
        files = {entry.filename.lower() for entry in archive.infolist() if entry.file_size}
        if not REQUIRED.issubset(files) or archive.testzip() is not None:
            raise ValueError("Missing or damaged tools")
    tmp = None
    try:
        with tempfile.NamedTemporaryFile(dir=output.parent, delete=False) as f:
            tmp = Path(f.name)
            f.write(binary)
            f.write(payload)
            f.write(TRAILER.pack(len(binary), MAGIC))
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp, output)
    finally:
        if tmp is not None:
            tmp.unlink(missing_ok=True)
    print("Package:", output, len(binary) + len(payload) + TRAILER.size, "bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("app", "payload", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    build(args.app, args.payload, args.output)
