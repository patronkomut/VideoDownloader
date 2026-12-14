import io
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from release_inventory import ROOT, certificate_table, payload, sha


class InventoryTests(unittest.TestCase):
    def test_invalid_header(self):
        for data in [b"", b"MZ", b"MZ" + bytes(90)]:
            with self.assertRaises(ValueError):
                certificate_table(data)

    def test_release_loader_metadata(self):
        self.assertTrue(certificate_table((ROOT / "src/wv/WebView2Loader.dll").read_bytes()))

    def test_package_integrity(self):
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as archive:
            archive.writestr("example.txt", b"fixture")
        data = buf.getvalue()
        digest = sha(data)
        with tempfile.TemporaryDirectory() as d:
            base = Path(d)
            part = base / "paket.001"
            part.write_bytes(data)
            manifest = base / "paket.txt"
            lines = f"boyut {len(data)}\nsha {digest}\nparca paket.001 {len(data)} {digest}\n"
            manifest.write_text(lines)
            self.assertEqual(payload(base).read(), data)
            part.write_bytes(b"!" + data[1:])
            with self.assertRaises(ValueError):
                payload(base)
            part.write_bytes(data)
            manifest.write_text(lines.replace(digest, "0"*64, 1))
            with self.assertRaises(ValueError):
                payload(base)


if __name__ == "__main__":
    unittest.main()
