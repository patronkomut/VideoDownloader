"""Offline packaging tests. No certificate, network or real signatures are used."""
import hashlib
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from sign_release import candidate_notes, stage


class Packaging(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.exe = Path(tmp.name) / "app.exe"
        self.output = self.exe.parent / "out"
        self.original = b"MZ" + "6.2.4".encode("utf-16le")
        self.exe.write_bytes(self.original)

    def build(self, run):
        stage(self.exe, self.output, "6.2.4", "a"*40, "https://example.invalid", "signtool", run)

    def test_unpublished_candidate(self):
        digest = hashlib.sha256(self.original).hexdigest()
        manifest = f"surum 6.2.4\napp {len(self.original)} {digest}\npaket 0\ntam 0 -\nnot Türkçe\nnot-en English\n"
        self.assertEqual(candidate_notes("6.2.4", self.original, manifest, []), ["not Türkçe", "not-en English"])
        for version, data, tags in [("6.2.4", self.original, ["v6.2.4"]),
                                    ("6.2.3", self.original, []), ("6.2.4", b"changed", [])]:
            with self.assertRaises(ValueError):
                candidate_notes(version, data, manifest, tags)

    def test_fail_closed(self):
        for step in ["sign", "verify"]:
            def fail(cmd, check):
                if cmd[1] == step:
                    raise subprocess.CalledProcessError(1, cmd)
            with self.assertRaises(subprocess.CalledProcessError):
                self.build(fail)
            self.assertFalse(self.output.exists())
        with self.assertRaises(ValueError):
            self.build(lambda cmd, check: None)
        self.assertFalse(self.output.exists())

    def test_test_build_rejected(self):
        self.exe.write_bytes(self.original + "vd_test_cmd.txt".encode("utf-16le"))
        with self.assertRaises(ValueError):
            self.build(lambda *a, **k: self.fail())

    def test_staged_hash_matches_final_bytes(self):
        calls = []
        def fake(cmd, check):
            self.assertTrue(check)
            calls.append(cmd[1])
            if cmd[1] == "sign":
                Path(cmd[-1]).write_bytes(self.original + b"test-fixture")
            else:
                self.assertIn("/tw", cmd)
        self.build(fake)
        self.assertEqual(calls, ["sign", "verify"])
        data = (self.output / "VideoDownloader.exe").read_bytes()
        self.assertEqual(self.exe.read_bytes(), self.original)
        self.assertEqual(data, (self.output / "guncelleme/app.exe").read_bytes())
        lines = (self.output / "guncelleme/surum.txt").read_text().splitlines()
        self.assertEqual(lines[1], f"app {len(data)} {hashlib.sha256(data).hexdigest()}")
        self.assertIn("paket 0", lines)


if __name__ == "__main__":
    unittest.main()
