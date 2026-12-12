# Biome kit builder

Run from the repository root with Python 3.10 or newer.

```sh
python -m pip install -r tools/biome_kit/requirements.txt
python -m unittest discover -s tests -p "test_biome_kit*.py"
python tools/build_biome_kit.py --pack kit-chess-hubs
```

Tests generate small synthetic sheets under `tmp/`. Actual builds use the masters
listed in `tools/biome_kit_manifest.json`, normally under `../asset-sources/biome-kits/`.
Omit `--pack` to build all seven packs. Use `--manifest PATH` to select a different
manifest. Relative paths inside it resolve from the repository root.

## Changing a pack

- Edit its recipe in `packs/`. Each `build(spec)` returns a mapping from runtime
  sprite ID to a Pillow image or a list of equal-sized frames, paired with one
  anchor in physical pixels. Keep IDs aligned with `src/BiomeKit.h`.
- Share pixel operations in `sampling.py` and `props.py`, ground materials in
  `terrain.py` and `transitions.py`, and wall projection in `walls/`.
- Register a new recipe in `cli.BUILDERS` and the manifest. Give it a test
  that exercises its ID ranges and anchors using generated inputs.
- `archive.py` handles the 2× to logical anchor conversion, Q80 WebP encoding,
  index and schema. Each ZIP is staged under `tmp/` and replaced only when its
  bytes change. Keep outputs on the same filesystem as `tmp/` for atomic replacement.
