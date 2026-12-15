"""Read release metadata from this checkout, including for past candidates."""
import json
from pathlib import Path
import re
import subprocess


def version_number(version):
    if not re.fullmatch(r'[0-9]{1,2}\.[0-9]{1,2}\.[0-9]{1,2}', version):
        raise ValueError(f'Invalid release version {version!r}')
    major, minor, patch = map(int, version.split('.'))
    return major * 10000 + minor * 100 + patch


def previous_version(version, tags):
    current = version_number(version)
    older = [tag[1:] for tag in tags if re.fullmatch(r'v[0-9]{1,2}\.[0-9]{1,2}\.[0-9]{1,2}', tag)
             and version_number(tag[1:]) < current]
    if not older:
        raise ValueError('No previous release tag in the checked-out history')
    return max(older, key=version_number)


def current_version(root):
    line = (root / 'guncelleme/surum.txt').read_text(encoding='utf8').splitlines()[0]
    key, version = line.split()
    if key != 'surum':
        raise ValueError('No release version')
    version_number(version)
    return version


def inventory(root, version):
    version_number(version)
    report = json.loads((root / 'tests' / f'inventory-{version}.json').read_text(encoding='utf8'))
    if report['release'] != version or report['files'][0]['file'] != 'VideoDownloader.exe':
        raise ValueError('Unexpected release inventory')
    return report


def previous_release(root):
    tags = subprocess.check_output(['git', 'tag', '--merged', 'HEAD', '--list', 'v*'],
                                   text=True, cwd=root).splitlines()
    return previous_version(current_version(root), tags)


if __name__ == '__main__':
    base = Path(__file__).resolve().parents[1]
    print(previous_release(base), '->', current_version(base))
