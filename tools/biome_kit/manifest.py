"""Parse the versioned biome manifest. Paths are relative to the repository, not the caller's cwd."""

from __future__ import annotations

import json
from collections.abc import Collection
from pathlib import Path

from .model import PackSpec

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_MANIFEST = ROOT / "tools" / "biome_kit_manifest.json"


def _path(value: object, field: str) -> Path:
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f"{field} must be a non-empty path")
    return (ROOT / value).resolve()


def _input(value: object, field: str) -> Path:
    path = _path(value, field)
    if not path.is_file():
        raise ValueError(f"Missing {field}: {path}")
    return path


def load_packs(manifest: Path, selected: str, available: Collection[str]) -> list[PackSpec]:
    """Validate all selected sources before replacing any pack. A single build needs only its own masters."""
    data = json.loads(manifest.read_text(encoding="utf-8"))
    if not isinstance(data, dict) or data.get("version") != 1:
        raise ValueError("Expected a version 1 biome kit manifest")
    scale, quality = data.get("scale", 2), data.get("webp_quality", 80)
    if type(scale) is not int or scale != 2:
        raise ValueError("Biome kits require scale 2 to match the game's sprite scale")
    if type(quality) is not int or quality != 80:
        raise ValueError("Biome kits require webp_quality 80")
    packs = data.get("packs")
    if not isinstance(packs, dict) or not packs:
        raise ValueError("Expected a non-empty 'packs' object")

    targets = list(packs) if selected == "all" else [selected]
    result = []
    outputs: set[Path] = set()
    for name in targets:
        if name not in available or name not in packs:
            choices = ", ".join(key for key in packs if key in available)
            raise ValueError(f"Unknown biome kit pack '{name}'. Available: {choices}")
        entry = packs[name]
        if not isinstance(entry, dict) or not isinstance(entry.get("sources"), dict) or not entry["sources"]:
            raise ValueError(f"[{name}] Expected a non-empty 'sources' object")
        output = _path(entry.get("output_zip"), f"[{name}] output_zip")
        if output in outputs:
            raise ValueError(f"[{name}] Duplicate output_zip: {output}")
        outputs.add(output)
        sources = {key: _input(value, f"[{name}] source '{key}'") for key, value in entry["sources"].items()}
        layout = _input(entry.get("layout"), f"[{name}] layout") if name == "kit-riverside" else None
        result.append(PackSpec(name, sources, output, scale, quality, layout))
    return result
