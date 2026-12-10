import importlib.util
from io import BytesIO
from pathlib import Path
import unittest
import zipfile

import numpy as np
from PIL import Image


REPO_ROOT = Path(__file__).resolve().parents[1]
BUILD_SCRIPT = REPO_ROOT / "tools" / "build_biome_kit.py"


def load_build_module():
    spec = importlib.util.spec_from_file_location("build_biome_kit", BUILD_SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class BiomeKitPackTests(unittest.TestCase):
    def test_riverside_water_frames_animate_and_fade_at_dry_edges(self):
        mod = load_build_module()
        tile_w, tile_h = 72, 36
        inland = mod.make_riverside_water_frames(tile_w, tile_h, 0, 0, 15)
        shore = mod.make_riverside_water_frames(tile_w, tile_h, 0, 0, 6)
        self.assertEqual(len(inland), 6)
        self.assertEqual(len(shore), 6)
        self.assertEqual(len({frame.tobytes() for frame in inland}), 6)
        yy, xx = np.mgrid[0:tile_h * 2, 0:tile_w * 2]
        dx = (xx + 0.5 - tile_w) / tile_w
        dy = (yy + 0.5 - tile_h) / tile_h
        inside = np.abs(dx) + np.abs(dy) <= 1.0
        dry_edge = inside & (0.5 * (dx + dy) + 0.5 < 0.025)
        for deep_frame, shore_frame in zip(inland, shore):
            alpha = np.asarray(shore_frame.getchannel("A"))
            self.assertTrue(np.all(alpha[~inside] == 0))
            self.assertLessEqual(np.max(alpha[dry_edge]), 2)
            self.assertGreater(np.max(alpha), 10)
            self.assertLess(np.sum(alpha), np.sum(np.asarray(deep_frame.getchannel("A"))))

    def test_waving_banner_generator_emits_six_distinct_frames_with_locked_pole(self):
        mod = load_build_module()
        # Synthetic banner: brown wooden spear pole in lower half + crimson cloth in upper-left.
        rgba = np.zeros((160, 120, 4), dtype=np.uint8)
        rgba[16:152, 56:64] = (128, 84, 48, 255)   # straight wooden shaft
        rgba[28:116, 18:56] = (205, 42, 34, 255)   # crimson banner cloth
        frames_img, anchor = mod.make_waving_banner_frames(
            (Image.fromarray(rgba, "RGBA"), (60, 152)), scale=2, frame_count=6)
        self.assertEqual(len(frames_img), 6)
        self.assertEqual(len(anchor), 2)
        frames = [np.asarray(f, dtype=np.uint8) for f in frames_img]
        pad = 16
        for frame in frames:
            self.assertEqual(frame.shape, (160 + pad * 2, 120 + pad * 2, 4))
            self.assertGreater(int(np.count_nonzero(frame[:, :, 3] > 0)), 0)
        # Cloth region must animate across frames while the lower spear shaft stays locked.
        diffs = [int(np.abs(frames[i][40 + pad : 96 + pad, 18 + pad : 52 + pad, 3].astype(int)
                            - frames[0][40 + pad : 96 + pad, 18 + pad : 52 + pad, 3].astype(int)).sum())
                 for i in range(1, 6)]
        self.assertGreater(max(diffs), 0)
        for i in range(1, 6):
            np.testing.assert_array_equal(
                frames[i][124 + pad : 152 + pad, 56 + pad : 64 + pad],
                frames[0][124 + pad : 152 + pad, 56 + pad : 64 + pad])

    def test_local_mountain_sect_pack_ships_complete_six_frame_banners(self):
        sect_zip = REPO_ROOT / "work" / "game-dev" / "resource" / "kit-mountain-sect.zip"
        if not sect_zip.exists():
            self.skipTest("local kit-mountain-sect.zip not built on disk")
        with zipfile.ZipFile(sect_zip) as zf:
            names = set(zf.namelist())
            index_ids = set()
            for line in zf.read("index.txt").decode("utf-8").splitlines():
                if ":" in line:
                    index_ids.add(int(line.split(":", 1)[0].strip()))
            for banner_id in (387, 388):
                self.assertIn(banner_id, index_ids)
                self.assertNotIn(f"{banner_id}.webp", names)
                sizes = set()
                for frame_idx in range(6):
                    entry = f"{banner_id}_{frame_idx}.webp"
                    self.assertIn(entry, names)
                    im = Image.open(BytesIO(zf.read(entry))).convert("RGBA")
                    sizes.add(im.size)
                self.assertEqual(len(sizes), 1, f"banner {banner_id} frame sizes must match")


if __name__ == "__main__":
    unittest.main()
