"""Reuse the tools from an existing portable package with a newly built app."""
import argparse
from pathlib import Path

from paketle import build

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "app", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    build(args.app, args.source, args.output, reuse=True)
