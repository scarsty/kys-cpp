#!/usr/bin/env python3
"""Compile all biome kits, or select one with --pack kit-mountain-sect."""

import sys
from pathlib import Path

if __name__ == "__main__":
    if not __package__:
        sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    from tools.biome_kit.cli import main

    raise SystemExit(main())
