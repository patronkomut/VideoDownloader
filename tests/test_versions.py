from pathlib import Path
import hashlib
from release_versions import current_version, inventory, previous_version, version_number

root = Path(__file__).resolve().parents[1]
assert previous_version("7.0.0", ["v7.0.0", "v7.1.0", "v6.2.9", "v6.2.10", "v7.0.0-rc1"]) == "6.2.10"
assert previous_version("6.3.0", ["v6.2.9", "v6.2.11", "unrelated", "v6.3.0"]) == "6.2.11"
assert version_number("6.2.11") == 60211
for wrong in ("1.2", "v1.2.3", "1.100.0", "beta", "1.2.-1"):
    try:
        version_number(wrong)
    except ValueError:
        continue
    raise AssertionError(wrong)
version = current_version(root)
record = inventory(root, version)['files'][0]
binary = (root / 'VideoDownloader.exe').read_bytes()
assert record['bytes'] == len(binary) and record['sha256'] == hashlib.sha256(binary).hexdigest()
print("Version selection and current application inventory verified", version)
