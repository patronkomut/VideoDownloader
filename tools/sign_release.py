"""Stage a timestamped Windows release without publishing or handling private keys."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def candidate_notes(version, data, manifest, tags):
    lines = manifest.splitlines()
    current = lines[0].split()[1]
    if f"v{version}" in tags or tuple(map(int, version.split("."))) < tuple(map(int, current.split("."))):
        raise ValueError("Refusing to replace an older or tagged release")
    if version != current:
        return []
    expected = f"app {len(data)} {hashlib.sha256(data).hexdigest()}"
    if lines[1] != expected:
        raise ValueError("Rebuild or refresh the unsigned candidate manifest before signing")
    return [line for line in lines[4:] if re.match(r"^not(?:-[a-z]{2})? ", line)]


def stage(binary, output, version, thumbprint, timestamp, signtool, run=subprocess.run, notes=()):
    if not re.fullmatch(r"[0-9A-Fa-f]{40}", thumbprint):
        raise ValueError("Expected a public certificate thumbprint from the Windows certificate store")
    if not re.fullmatch(r"https?://[^\s]+", timestamp):
        raise ValueError("An RFC 3161 timestamp URL is required")
    if not re.fullmatch(r"\d{1,2}\.\d{1,2}\.\d{1,2}", version):
        raise ValueError("Invalid release version")
    data = binary.read_bytes()
    if not data.startswith(b"MZ") or version.encode("utf-16le") not in data or "vd_test_cmd.txt".encode("utf-16le") in data:
        raise ValueError("Expected the production build of the requested version")
    if output.exists():
        raise FileExistsError(output)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        staging = Path(tmp) / "release"
        update = staging / "guncelleme"
        update.mkdir(parents=True)
        exe = staging / "VideoDownloader.exe"
        exe.write_bytes(data)
        # /sha1 selects a certificate. Both the signing and timestamp digests use SHA-256.
        run([signtool, "sign", "/sha1", thumbprint, "/fd", "SHA256", "/tr", timestamp,
             "/td", "SHA256", str(exe)], check=True)
        run([signtool, "verify", "/pa", "/all", "/tw", str(exe)], check=True)
        signed = exe.read_bytes()
        if signed == data or len(signed) >= 32 * 1024 * 1024:
            raise ValueError("Missing signature or file exceeds updater size limit")
        shutil.copyfile(exe, update / "app.exe")
        digest = hashlib.sha256(signed).hexdigest()
        # Legacy clients append the old payload when paket equals its size.
        # Zero keeps the signed executable intact. paket.txt is independent.
        manifest = f"surum {version}\napp {len(signed)} {digest}\npaket 0\ntam 0 -\n"
        manifest += "".join(line + "\n" for line in notes)
        (update / "surum.txt").write_bytes(manifest.encode())
        staging.rename(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--thumbprint", required=True)
    parser.add_argument("--timestamp", required=True)
    parser.add_argument("--signtool", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if not args.signtool.is_absolute() or not args.signtool.is_file():
        parser.error("Provide the absolute path to Windows SDK signtool.exe")
    version = re.search(r'#define APP_VERSION L"([0-9.]+)"', (ROOT / "src/common.h").read_text(encoding="utf8"))[1]
    tags = subprocess.check_output(["git", "tag", "--list", "v" + version], cwd=ROOT, text=True).splitlines()
    notes = candidate_notes(version, (ROOT / "src/app.exe").read_bytes(),
                            (ROOT / "guncelleme/surum.txt").read_text(encoding="utf8"), tags)
    from release_inventory import inventory
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        if args.out.exists():
            raise FileExistsError(args.out)
        candidate = Path(tmp) / "signed"
        stage(ROOT / "src/app.exe", candidate, version, args.thumbprint, args.timestamp, str(args.signtool), notes=notes)
        report = inventory(candidate / "VideoDownloader.exe", args.signtool)
        if report["files"][0]["windows_trust"] != "verified":
            raise ValueError("Signed application failed verification")
        report["release"] = version
        for item in report["files"]:
            if item["windows_trust"] != "verified":
                print("Review before publication:", item["file"], item["sha256"])
        (candidate / "inventory.json").write_text(json.dumps(report, indent=2), encoding="utf8")
        candidate.rename(args.out)
