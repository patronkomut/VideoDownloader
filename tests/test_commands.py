"""Every command number sent to the main window must belong to one part of the program only.

The recorder is asked before the editor, so a shared number silently swallows the editor's button.
"""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
owners = {}
for name in ('main', 'download', 'recorder', 'editor', 'library', 'photos'):
    source = (ROOT / 'src' / f'{name}.c').read_text(encoding='utf8')
    source = re.sub(r'//[^\n]*', '', source)
    values = {}
    for body in re.findall(r'enum\s*\{([^}]*)\}', source):
        if not re.search(r'\bID_|\bP_ALBUMS\b', body):
            continue
        value = -1
        for item in filter(None, (part.strip() for part in body.split(','))):
            key, _, number = (part.strip() for part in item.partition('='))
            if number:
                value = int(number, 0) if number[0].isdigit() else values[number]
            else:
                value += 1
            values[key] = value
            if key.startswith('ID_') or 'P_ALBUMS' in body:
                other = owners.setdefault(value, (name, key))
                assert other[0] == name, f'{name}.c {key} and {other[0]}.c {other[1]} share command {value}'
    # NAME + 100 style numbers are how the clash appeared; ranges need their own entry in the enum.
    assert not re.search(r'case\s+ID_\w+\s*\+\s*\d', source), f'{name}.c uses an unnamed command number'
assert len(owners) > 50
print(f'{len(owners)} command numbers, no clash between modules')
