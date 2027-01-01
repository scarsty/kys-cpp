"""The browser must see the same relative names and bytes as the desktop game."""
import gzip
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from package_assets import TILE_LIMIT, bundles_present, package


class PackageTest(unittest.TestCase):
    def test_numbered_groups(self):
        with TemporaryDirectory() as temp:
            root = Path(temp)
            game, target = root / "game", root / "assets"
            files = {
                "resource/smap/10.webp": b"c" * (TILE_LIMIT // 2),
                "resource/smap/2.webp": b"b" * (TILE_LIMIT // 2),
                "resource/smap/1.webp": b"a" * (TILE_LIMIT // 2),
                "resource/mmap/1.webp": b"world",
                "biomes/biome.json": b'{"scene":[{"id":1,"kind":4}]}',
                "biomes/masks.png": b"mask",
                "resource/fight/fight008/0.png": b"sprite",
                "resource/fight/fight008/index.ka": b"\x01\x00\xff\xff",
                "resource/fight/fight008/anchors.json": b"{}",
                "resource/fight/fight008/variants/0-alt.png": b"alternate",
                "resource/fight/fight009/0.png": b"other",
                "music/1.mp3": b"one",
                "music/2.mp3": b"two",
                "save/0.zip": b"initial",
            }
            for name, data in files.items():
                path = game / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            (game / "save/11.zip").write_bytes(b"personal save")
            (game / "save/99.db").write_bytes(b"scratch")
            package(game, target)
            self.assertTrue(bundles_present(target))
            manifest = json.loads((target / "manifest.json").read_bytes())
            restored, bundles = {}, {}
            for filename, _, size, entries in manifest:
                packed = (target / filename).read_bytes()
                self.assertEqual(len(packed), size)
                data = gzip.decompress(packed)
                for name, offset, length, _ in entries:
                    self.assertNotIn(name, restored)
                    restored[name] = data[offset:offset + length]
                    bundles[name] = filename
            self.assertEqual(restored, files)
            self.assertEqual(bundles["resource/smap/1.webp"], bundles["resource/smap/2.webp"])
            self.assertNotEqual(bundles["resource/smap/1.webp"], bundles["resource/smap/10.webp"])
            group = "resource/fight/fight008/"
            self.assertEqual(len({bundles[k] for k in files if k.startswith(group)}), 1)
            self.assertNotEqual(bundles[group + "0.png"], bundles["resource/fight/fight009/0.png"])
            self.assertNotEqual(bundles["music/1.mp3"], bundles["music/2.mp3"])


if __name__ == "__main__":
    unittest.main()
