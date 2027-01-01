"""Small synthetic installation. No game files required."""
import io
import struct
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from PIL import Image

from install_dragon import install


def image(size, fmt="WEBP"):
    data = io.BytesIO()
    Image.new("RGBA", size, (180, 80, 0, 255)).save(data, fmt, lossless=True)
    return data.getvalue()


class InstallTest(unittest.TestCase):
    def test_numbered_overlay(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            base, kit, out = root / "2x", root / "hd.zip", root / "new"
            for sub in ("bin", "config", "save", "resource/head", "resource/item", "resource/fight", "resource/eft"):
                (base / sub).mkdir(parents=True)
            (base / "config/kysmod.ini").write_text("[game]\ntile_scale = 2\nbattle_mode = 2\n")
            (base / "bin/kys.exe").touch()
            (base / "save/0.zip").write_bytes(b"starting data")
            (base / "save/2.zip").write_bytes(b"private save")
            (base / "resource/smap-earth.zip").touch()
            (base / "resource/war.sta").write_bytes(b"mod")
            for group in ("head", "item"):
                (base / f"resource/{group}/1.webp").write_bytes(image((32, 32)))
            for bank in ("smap", "mmap"):
                with ZipFile(base / f"resource/{bank}.zip", "w") as z:
                    z.writestr("0.png", image((72, 36), "PNG"))
                    z.writestr("8_0.png", image((18, 10), "PNG"))
                    z.writestr("8_1.png", image((18, 10), "PNG"))
                    z.writestr("index.txt", "0: 36, 34\n8: -3, 8\n")
            with ZipFile(base / "resource/fight/fight101.zip", "w") as z:
                z.writestr("0.webp", image((8, 8)))
            tile = image((144, 72))
            metadata = {
                "biomes/biome.json": b'{"scene":[{"id":0,"kind":4}]}',
                "biomes/masks.png": image((144, 72), "PNG"),
                "biomes/cloud.webp": image((16, 16)),
                "resource/smap/index.json": b'{"sprites":[{"id":0,"image":"smap/0.webp"}]}',
                "resource/fight/fight008/anchors.json": b'{"sprites":[{"id":0,"feet":[]}]}',
                "resource/head/variants/140-you-ju.webp": image((24, 24)),
                "resource/smap/variants/0.webp": image((32, 32)),
                "resource/smap/connected/7-0.webp": image((32, 32)),
                "resource/smap/masks/13.png": image((16, 16), "PNG"),
            }
            with ZipFile(kit, "w") as z:
                for bank in ("smap", "mmap"):
                    z.writestr(f"resource/{bank}/0.webp", tile)
                    z.writestr(f"resource/{bank}/4_0.webp", tile)
                    z.writestr(f"resource/{bank}/4_1.webp", tile)
                    z.writestr(f"resource/{bank}/index.ka", struct.pack("<hh", 72, 68) + bytes(16))
                z.writestr("resource/eft/unassigned/713.webp", tile)
                z.writestr("resource/fight/fight008/0.webp", image((12, 20)))
                z.writestr("resource/fight/fight008/fightframe.txt", "1, 9\n")
                z.writestr("resource/fight/fight008/fightframe.ka", struct.pack("<5h", 0, 9, 0, 0, 0))
                for name, data in metadata.items():
                    z.writestr(name, data)
                z.writestr("resource/pack.json", b'{"version":2,"banks":{"scene":1,"stances":1}}')
                z.writestr("resource/fight/stances/index.json", b'{"sprites":[{"id":3113}]}')
                z.writestr("resource/packXjson", b"unexpected")
                z.writestr("resource/fight/MISSING.md", b"fight101")
                z.writestr("resource/fight/stances/3113.webp", image((24, 24)))
                z.writestr("resource/battle/7.webp", tile)
                z.writestr("resource/war.sta", b"wrong engine")
                z.writestr("save/1.zip", b"wrong save")
            install(base, kit, out, base / "bin")
            game = out / "game-dragon"
            self.assertIn("--showcase", (out / "demo-effects.bat").read_text())
            self.assertEqual([p.name for p in (game / "save").iterdir()], ["0.zip"])
            config = (game / "config/kysmod.ini").read_text()
            self.assertIn("tile_scale = 4", config)
            self.assertIn("dragon_art = 1", config)
            self.assertNotIn("dragon_role_fighters", config)
            self.assertIn("R111 = you-ju", config)
            for name, data in metadata.items():
                self.assertEqual((game / name).read_bytes(), data)
            self.assertEqual((game / "resource/pack.json").read_bytes(), b'{"version":2,"banks":{"scene":1}}')
            self.assertFalse((game / "resource/packXjson").exists())
            self.assertEqual((game / "resource/war.sta").read_bytes(), b"mod")
            self.assertFalse((game / "resource/smap-earth.zip").exists())
            self.assertFalse((game / "resource/fight/stances").exists())
            self.assertFalse((game / "resource/battle").exists())
            self.assertFalse((game / "resource/fight/fight101").exists())
            self.assertEqual((game / "resource/fight/MISSING.md").read_bytes(), b"fight101")
            self.assertFalse((game / "resource/fight/fight008/fightframe.ka").exists())
            self.assertFalse((game / "resource/eft/unassigned").exists())
            for bank in ("head", "item"):
                icon = Path("resource") / bank / "1.webp"
                self.assertEqual((game / icon).read_bytes(), (base / icon).read_bytes())
            group = game / "resource/smap"
            self.assertEqual((group / "0.webp").read_bytes(), tile)
            with Image.open(group / "8_1.webp") as sprite:
                self.assertEqual(sprite.size, (36, 20))
            self.assertFalse((group / "4.webp").exists())
            self.assertEqual((group / "4_1.webp").read_bytes(), tile)
            self.assertEqual((group / "index.txt").read_text(), "0: 72, 68\n4: 0, 0\n8: -6, 16\n")
            self.assertEqual(struct.unpack_from("<hh", (group / "index.ka").read_bytes(), 32), (-6, 16))
            self.assertEqual((game / "resource/fight/fight008/fightframe.txt").read_text(), "1, 9\n")
            install(base, kit, root / "plain", base / "bin", extras=False)
            plain = root / "plain/game-dragon"
            self.assertFalse((plain.parent / "demo-effects.bat").exists())
            self.assertNotIn("dragon_", (plain / "config/kysmod.ini").read_text())
            for name in (*metadata, "resource/pack.json", "resource/fight/stances/index.json"):
                self.assertFalse((plain / name).exists())
            for name in ("smap/0.webp", "smap/index.txt", "smap/index.ka", "fight/fight008/0.webp",
                         "fight/fight008/fightframe.txt", "smap/4_0.webp", "smap/4_1.webp"):
                self.assertEqual((plain / "resource" / name).read_bytes(), (game / "resource" / name).read_bytes())
            with self.assertRaises(ValueError):
                install(base, kit, out, base / "bin")


if __name__ == "__main__":
    unittest.main()
