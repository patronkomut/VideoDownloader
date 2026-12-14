"""Verify both portable packaging modes without starting an executable."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src/araclar"))
from paketle import MAGIC, REQUIRED, TRAILER, build, previous_payload


class PackagingTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        root = Path(directory.name)
        self.app = root / "app.exe"
        self.payload = root / "payload.zip"
        self.output = root / "portable.exe"
        self.app.write_bytes(b"MZ-new")
        self.output.write_bytes(b"original")
        with zipfile.ZipFile(self.payload, "w") as archive:
            for name in sorted(REQUIRED):
                archive.writestr(name, b"fixture")

    def test_reuse(self):
        build(self.app, self.payload, self.output)
        second = self.output.with_name("second.exe")
        self.app.write_bytes(b"MZ-another")
        build(self.app, self.output, second, reuse=True)
        self.assertEqual(previous_payload(second), self.payload.read_bytes())
        self.assertEqual(second.read_bytes()[:10], b"MZ-another")

    def test_bad_input(self):
        for data in [b"", b"MZinvalid", b"MZ" + TRAILER.pack(999, MAGIC)]:
            self.payload.write_bytes(data)
            with self.assertRaises(ValueError):
                build(self.app, self.payload, self.output, reuse=True)
            self.assertEqual(self.output.read_bytes(), b"original")

    def test_corrupt_zip(self):
        self.payload.write_bytes(self.payload.read_bytes().replace(b"fixture", b"damaged", 1))
        with self.assertRaises((ValueError, zipfile.BadZipFile)):
            build(self.app, self.payload, self.output)
        self.assertEqual(self.output.read_bytes(), b"original")

    def test_write_failure(self):
        before = set(self.output.parent.iterdir())
        with patch("paketle.os.fsync", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                build(self.app, self.payload, self.output)
        self.assertEqual(self.output.read_bytes(), b"original")
        self.assertEqual(before, set(self.output.parent.iterdir()))


if __name__ == "__main__":
    unittest.main()
