"""Biome kit contracts, exercised with synthetic masters and temporary output directories."""

from __future__ import annotations

import json
import sys
import unittest
from contextlib import redirect_stdout
from io import BytesIO, StringIO
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
from zipfile import ZipFile

import numpy as np
from PIL import Image, ImageDraw

if __name__ == "__main__" and not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from tools.biome_kit import archive, cli
from tools.biome_kit.manifest import load_packs
from tools.biome_kit.model import PackSpec
from tools.biome_kit.packs import chess_hubs, mountain_cave, mountain_sect, riverside, shared_nature
from tools.biome_kit.props import (
    chroma_key_magenta,
    flip_prop,
    make_waving_banner_frames,
    split_prop,
    visible_crop,
)
from tools.biome_kit.sampling import diamond_coordinates, sample_bilinear_clamp, sample_bilinear_wrap
from tools.biome_kit.walls.geometry import arm_boxes, crop_wall
from tools.biome_kit.walls.railings import build_balustrade_tile, build_wood_fence_tile
from tools.biome_kit.walls.roofs import build_masonry_wall


class SpriteTests(unittest.TestCase):
    def test_bilinear_sampling_wraps_ground_and_clamps_elevations(self) -> None:
        pixels = np.array([[[0], [20]], [[80], [100]]], dtype=np.uint8)
        u = np.array([-0.25, 0.25, 0.50, 0.75, 1.25])
        v = np.full_like(u, 0.25)
        np.testing.assert_allclose(sample_bilinear_wrap(pixels, u, v)[:, 0], [20, 0, 10, 20, 0])
        np.testing.assert_allclose(sample_bilinear_clamp(pixels, u, v + 1)[:, 0], [100, 80, 90, 100, 80])
        np.testing.assert_allclose(
            sample_bilinear_clamp(pixels, u, v - 1, wrap_u=False)[:, 0], [0, 5, 10, 15, 20]
        )

    def test_diamond_padding_keeps_center_and_shape(self) -> None:
        for plain, padded in zip(
            diamond_coordinates(36, 18), diamond_coordinates(36, 18, padding=6), strict=True
        ):
            np.testing.assert_array_equal(plain, padded[6:-6])
        fx, fy, mask = diamond_coordinates(36, 18, extent=1)
        self.assertAlmostEqual(float(fx.mean()), 0.5)
        self.assertAlmostEqual(float(fy.mean()), 0.5)
        self.assertEqual(mask.sum(), 36 * 18 * 2)

    def test_chroma_key_preserves_leaves_and_despills_fringe(self) -> None:
        rgb = np.array([[[255, 0, 255], [160, 110, 180], [15, 95, 30]]], dtype=np.uint8)
        out = chroma_key_magenta(rgb, foliage_mode="green")
        self.assertEqual(out[0, 0, 3], 0)
        self.assertTrue(0 < out[0, 1, 3] < 255)
        self.assertLess(out[0, 1, 2], out[0, 1, 1])
        np.testing.assert_array_equal(out[0, 2], [15, 95, 30, 255])
        with self.assertRaisesRegex(ValueError, "No visible pixels"):
            visible_crop(out[:, :1])

    def test_split_prop_keeps_each_pixel_once_and_shifts_both_pivots(self) -> None:
        image = Image.new("RGBA", (11, 9), (140, 20, 90, 128))
        sprite = image, (4, 7)
        self.assertEqual(flip_prop(sprite)[1], (7, 7))
        self.assertEqual(flip_prop(flip_prop(sprite)), sprite)
        for offset, pieces in (
            (2, split_prop(sprite, 4, 2, axis="x")),
            (-2, split_prop(sprite, 4, 2, axis="y")),
        ):
            with self.subTest(offset=offset):
                (back, a), (front, b) = pieces
                self.assertEqual(a, (4 - offset, 6))
                self.assertEqual(b, (4 + offset, 8))
                self.assertEqual(front.getpixel((4, 0)), image.getpixel((4, 0)))
                self.assertEqual(Image.alpha_composite(back, front), image)

    def test_wall_arms_reach_only_connected_edges_in_nesw_order(self) -> None:
        self.assertEqual(arm_boxes(0, 0.25), [(0.25, 0.75, 0.25, 0.75)])
        for mask in range(16):
            with self.subTest(mask=mask):
                boxes = arm_boxes(mask, 0.25)
                edges = (
                    any(b[2] == 0 for b in boxes),
                    any(b[1] == 1 for b in boxes),
                    any(b[3] == 1 for b in boxes),
                    any(b[0] == 0 for b in boxes),
                )
                self.assertEqual(edges, tuple(bool(mask & bit) for bit in (1, 2, 4, 8)))

    def test_wall_trimming_preserves_projected_anchor_even_above_ground(self) -> None:
        canvas = np.zeros((12, 20, 4), dtype=np.float32)
        canvas[1:7, 4:18, 3] = 255
        image, anchor = crop_wall(canvas, (9, 11))
        self.assertEqual(image.size, (14, 6))
        self.assertEqual(anchor, (5, 10))

    def test_pitched_and_flat_roofs_share_the_same_ground_contact(self) -> None:
        band = np.full((24, 40, 3), 120, dtype=np.float32)
        for mask in (0, 3, 5, 15):
            with self.subTest(mask=mask):
                options = (band, band, band, 36, 18, 96, mask)
                for image, (ax, ay) in (
                    build_masonry_wall(*options, ridge_rgb=(110, 110, 110)),
                    build_masonry_wall(*options, flat_cap_rgb=(80, 60, 40)),
                ):
                    self.assertEqual(image.getchannel("A").getpixel((ax, ay - 4)), 255)
                    self.assertGreaterEqual(ay, 96)
                    self.assertEqual(image.getbbox(), (0, 0, *image.size))

    def test_open_panels_leave_holes_without_moving_the_rail_or_post(self) -> None:
        for renderer, height, band in (
            (build_balustrade_tile, 112, slice(388, 486)),
            (build_wood_fence_tile, 104, slice(178, 366)),
        ):
            with self.subTest(renderer=renderer.__name__):
                sheet = np.full((768, 512, 4), 255, dtype=np.uint8)
                solid, anchor = renderer(sheet, 72, 36, height, 10)
                sheet[band, 80:400, 3] = 0
                open_panel, pivot = renderer(sheet, 72, 36, height, 10)
                self.assertEqual(pivot, anchor)
                self.assertEqual(open_panel.size, solid.size)
                filled = np.asarray(solid.getchannel("A"))
                cutout = np.asarray(open_panel.getchannel("A"))
                self.assertGreater(np.count_nonzero((filled == 255) & (cutout == 0)), 10)
                self.assertTrue(np.all(cutout <= filled))

    def test_only_corners_surrounded_by_deep_water_receive_glints(self) -> None:
        neighbors = np.full((3, 3), "W")
        self.assertEqual(riverside.wet_corner_mask(neighbors), 15)
        neighbors[1, 0] = "D"
        self.assertEqual(riverside.wet_corner_mask(neighbors), 6)
        neighbors[0, 2] = "B"
        self.assertEqual(riverside.wet_corner_mask(neighbors), 4)
        neighbors[2, 2] = "F"
        self.assertEqual(riverside.wet_corner_mask(neighbors), 0)

    def test_riverside_water_frames_animate_and_fade_at_dry_edges(self) -> None:
        tile_w, tile_h = 72, 36
        inland = riverside.make_riverside_water_frames(tile_w, tile_h, 0, 0, 15)
        shore = riverside.make_riverside_water_frames(tile_w, tile_h, 0, 0, 6)
        self.assertEqual(len(inland), 6)
        self.assertEqual(len(shore), 6)
        self.assertEqual(len({frame.tobytes() for frame in inland}), 6)
        yy, xx = np.mgrid[0 : tile_h * 2, 0 : tile_w * 2]
        dx = (xx + 0.5 - tile_w) / tile_w
        dy = (yy + 0.5 - tile_h) / tile_h
        inside = np.abs(dx) + np.abs(dy) <= 1.0
        dry_edge = inside & (0.5 * (dx + dy) + 0.5 < 0.025)
        for deep_frame, shore_frame in zip(inland, shore, strict=True):
            alpha = np.asarray(shore_frame.getchannel("A"))
            self.assertTrue(np.all(alpha[~inside] == 0))
            self.assertLessEqual(np.max(alpha[dry_edge]), 2)
            self.assertGreater(np.max(alpha), 10)
            self.assertLess(np.sum(alpha), np.sum(np.asarray(deep_frame.getchannel("A"))))

    def test_waving_banner_generator_emits_six_distinct_frames_with_locked_pole(self) -> None:
        # Synthetic banner: brown wooden spear pole in lower half + crimson cloth in upper-left.
        rgba = np.zeros((160, 120, 4), dtype=np.uint8)
        rgba[16:152, 56:64] = (128, 84, 48, 255)  # straight wooden shaft
        rgba[28:116, 18:56] = (205, 42, 34, 255)  # crimson banner cloth
        frames_img, anchor = make_waving_banner_frames(
            (Image.fromarray(rgba), (60, 152)), scale=2, frame_count=6
        )
        self.assertEqual(len(frames_img), 6)
        self.assertEqual(anchor, (76, 168))
        frames = [np.asarray(f, dtype=np.uint8) for f in frames_img]
        pad = 16
        for frame in frames:
            self.assertEqual(frame.shape, (160 + pad * 2, 120 + pad * 2, 4))
            self.assertGreater(int(np.count_nonzero(frame[:, :, 3] > 0)), 0)
        # Cloth region must animate across frames while the lower spear shaft stays locked.
        self.assertEqual(len({frame[56:112, 34:68].tobytes() for frame in frames}), 6)
        for i in range(1, 6):
            np.testing.assert_array_equal(
                frames[i][124 + pad : 152 + pad, 56 + pad : 64 + pad],
                frames[0][124 + pad : 152 + pad, 56 + pad : 64 + pad],
            )


class PackTests(unittest.TestCase):
    def setUp(self) -> None:
        scratch = Path(__file__).resolve().parents[1] / "tmp"
        scratch.mkdir(exist_ok=True)
        directory = TemporaryDirectory(dir=scratch)
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.output = self.root / "out.zip"
        self.manifest = self.root / "manifest.json"
        self.ground = self.root / "ground.png"
        self.sheet = self.root / "sheet.png"
        pixels = np.random.default_rng(16).integers(0, 256, (64, 64, 3), dtype=np.uint8)
        Image.fromarray(pixels).save(self.ground)
        sheet = Image.new("RGB", (128, 128), "magenta")
        draw = ImageDraw.Draw(sheet)
        for x, y in ((0, 0), (64, 0), (0, 64), (64, 64)):
            draw.rectangle((x + 18, y + 5, x + 40, y + 56), fill=(205, 42, 34))
        sheet.save(self.sheet)

    def _snow_manifest(self, **overrides: object) -> None:
        entry = {
            "sources": {"ground_snow": str(self.ground), "snow_trees_rocks_2x2": str(self.sheet)},
            "output_zip": str(self.output),
        }
        data = {"version": 1, "packs": {"kit-snow-mountain": entry}, **overrides}
        self.manifest.write_text(json.dumps(data), encoding="utf-8")

    def test_cli_builds_reproducible_snow_pack_with_logical_anchors(self) -> None:
        self._snow_manifest()
        with redirect_stdout(StringIO()):
            self.assertEqual(cli.main(["--manifest", str(self.manifest)]), 0)
            first = self.output.read_bytes()
            with patch.object(Path, "replace", side_effect=AssertionError("rewrote identical ZIP")):
                self.assertEqual(
                    cli.main(["--manifest", str(self.manifest), "--pack", "kit-snow-mountain"]), 0
                )
        self.assertEqual(self.output.read_bytes(), first)
        with ZipFile(self.output) as zf:
            self.assertEqual(zf.read("kit_schema.txt"), b"biome-kit-v5\n")
            ids = [*range(16), *range(32, 42)]
            self.assertEqual(
                set(zf.namelist()), {"index.txt", "kit_schema.txt", *(f"{sid}.webp" for sid in ids)}
            )
            index = zf.read("index.txt").decode().splitlines()
            self.assertEqual([int(line.split(":")[0]) for line in index], ids)
            self.assertEqual(index[:16], [f"{sid}: 36, 34" for sid in range(16)])
            with Image.open(BytesIO(zf.read("0.webp"))) as tile:
                self.assertEqual(tile.size, (144, 72))
                alpha = tile.getchannel("A")
                self.assertEqual(alpha.getpixel((0, 0)), 0)
                self.assertEqual(alpha.getpixel((72, 36)), 255)

    def test_all_preflights_missing_files_but_single_pack_skips_other_sources(self) -> None:
        self._snow_manifest()
        data = json.loads(self.manifest.read_text())
        data["packs"]["kit-mountain-cave"] = {
            "output_zip": str(self.root / "cave.zip"),
            "sources": {"cliff": str(self.root / "missing.png")},
        }
        self.manifest.write_text(json.dumps(data))
        specs = load_packs(self.manifest, "kit-snow-mountain", cli.BUILDERS)
        self.assertEqual([spec.name for spec in specs], ["kit-snow-mountain"])
        with self.assertRaisesRegex(ValueError, "kit-mountain-cave.*cliff"):
            load_packs(self.manifest, "all", cli.BUILDERS)
        self.assertFalse(self.output.exists())

    def test_manifest_rejects_unsupported_format_and_colliding_outputs(self) -> None:
        entry = {"sources": {"art": str(self.sheet)}, "output_zip": str(self.output)}
        for overrides, error in (
            ({"version": 2}, "version"),
            ({"scale": 1}, "scale"),
            ({"webp_quality": 70}, "webp_quality"),
            ({"packs": {"unknown": entry}}, "Unknown"),
            ({"packs": {"kit-snow-mountain": entry, "kit-chess-hubs": entry}}, "Duplicate output"),
            ({"packs": {"kit-riverside": entry}}, "layout"),
        ):
            with self.subTest(error=error):
                self._snow_manifest(**overrides)
                with self.assertRaisesRegex(ValueError, error):
                    load_packs(self.manifest, "all", cli.BUILDERS)

    def test_missing_source_names_the_pack_and_key(self) -> None:
        spec = PackSpec("kit-snow-mountain", {}, self.output, 2, 80)
        with self.assertRaisesRegex(ValueError, "kit-snow-mountain.*ground_snow"):
            cli.BUILDERS[spec.name](spec)

    def test_failed_encoding_leaves_previous_pack_intact(self) -> None:
        self.output.write_bytes(b"last good archive")
        spec = PackSpec("test", {}, self.output, 2, 80)
        image = Image.new("RGBA", (4, 4))
        with patch.object(archive, "encode_webp", side_effect=OSError("encoder failed")):
            with self.assertRaisesRegex(OSError, "encoder failed"):
                archive.write_kit_zip(spec, {1: (image, (0, 0))})
        self.assertEqual(self.output.read_bytes(), b"last good archive")

    def test_changed_pack_retries_a_transient_windows_lock(self) -> None:
        spec = PackSpec("test", {}, self.output, 2, 80)
        self.output.write_bytes(b"old")
        original_replace = Path.replace
        locked = PermissionError("sharing violation")
        locked.winerror = 32

        def replace(pending: Path, target: Path) -> Path:
            if not sleep.called:
                self.assertEqual(target.read_bytes(), b"old")
                raise locked
            return original_replace(pending, target)

        with patch.object(archive, "sleep") as sleep, patch.object(Path, "replace", replace):
            archive.write_kit_zip(spec, {7: (Image.new("RGB", (4, 4)), (7, 5))})
        sleep.assert_called_once()
        with ZipFile(self.output) as zf:
            self.assertEqual(zf.read("index.txt"), b"7: 4, 18\n")

    def test_invalid_animation_is_rejected_before_publishing(self) -> None:
        spec = PackSpec("test", {}, self.output, 2, 80)
        for frames in ([], [Image.new("RGB", (2, 2)), Image.new("RGB", (1, 2))]):
            with self.assertRaisesRegex(ValueError, "Sprite 42"):
                archive.write_kit_zip(spec, {42: (frames, (0, 0))})
        self.assertFalse(self.output.exists())

    def test_sect_banners_have_six_mirrored_frames_and_one_index_entry_each(self) -> None:
        spec = PackSpec("kit-mountain-sect", {"props_landmarks_2x2": self.sheet}, self.output, 2, 80)
        sprites = mountain_sect._landmarks(spec)
        self.assertEqual(archive.write_kit_zip(spec, sprites), 16)
        with ZipFile(self.output) as zf:
            ids = [int(line.split(b":")[0]) for line in zf.read("index.txt").splitlines()]
            self.assertEqual(ids, list(range(384, 390)))
            for sid in (387, 388):
                self.assertNotIn(f"{sid}.webp", zf.namelist())
                images = [Image.open(BytesIO(zf.read(f"{sid}_{i}.webp"))).convert("RGBA") for i in range(6)]
                self.assertEqual(len({image.size for image in images}), 1)
                self.assertEqual(len({image.tobytes() for image in images}), 6)
            for i in range(6):
                with (
                    Image.open(BytesIO(zf.read(f"387_{i}.webp"))) as left,
                    Image.open(BytesIO(zf.read(f"388_{i}.webp"))) as right,
                ):
                    self.assertEqual(
                        left.getchannel("A").transpose(Image.Transpose.FLIP_LEFT_RIGHT), right.getchannel("A")
                    )

    def test_hub_chart_without_ink_matches_every_surrounding_paving_phase(self) -> None:
        inlay = self.root / "inlay.png"
        Image.new("RGBA", (32, 32)).save(inlay)
        sources = dict.fromkeys(
            ("water", "bank_earth", "bank_grass", "peach_paving", "star_paving"), self.ground
        )
        sources.update(
            dict.fromkeys(
                ("hub_stations_2x2", "hub_landmarks_2x2", "peach_valley", "star_terrace"), self.sheet
            )
        )
        sources["star_inlay"] = inlay
        sprites = chess_hubs.build(PackSpec("kit-chess-hubs", sources, self.output, 2, 80))
        self.assertEqual(set(sprites), set(range(137)))
        for y in range(8):
            for x in range(8):
                self.assertEqual(sprites[72 + x + 8 * y], sprites[56 + x % 4 + 4 * (y % 4)])

    def test_cave_caps_share_floor_phase_and_hide_enclosed_cliff_faces(self) -> None:
        atlas = self.root / "rock.png"
        Image.new("RGB", (640, 256), (80, 90, 110)).save(atlas)
        basalt = self.root / "basalt.png"
        strip = Image.new("RGB", (640, 256), (40, 40, 40))
        ImageDraw.Draw(strip).rectangle((300, 210, 340, 255), fill=(70, 40, 24))
        strip.save(basalt)
        sources = {"cave_cliff_atlas": atlas, "ground_cave_floor": self.ground, "sanctum_basalt": basalt}
        sprites = mountain_cave.build(PackSpec("kit-mountain-cave", sources, self.output, 2, 80))
        self.assertEqual(set(sprites), set(range(51)))
        face = sprites[50][0]
        self.assertEqual(face.size, (512, 208))
        # The horizontal blend borrows the center column at both ends, never the hot foot at the rim.
        for x in (0, 256, 511):
            self.assertEqual(face.getpixel((x, 0)), (40, 40, 40, 255))
            self.assertGreater(face.getpixel((x, 207))[0], 70)
        for i in range(16):
            self.assertEqual(sprites[i][1], (72, 36))
            self.assertEqual(sprites[i + 16][1], (72, 36 + 176))
        exposed, enclosed = sprites[32][0], sprites[47][0]
        self.assertGreater(exposed.height, enclosed.height + 100)
        self.assertGreater(sprites[47][1][1], enclosed.height)

    def test_nature_has_both_soil_directions_and_four_alternates_each(self) -> None:
        sources = dict.fromkeys(
            ("ground_decals_2x2", "trees_2x2", "bamboo_grove_2x2", "props_nature_2x2", "props_ext_3x3"),
            self.sheet,
        )
        sources.update(ground_dirt=self.sheet, ground_grass=self.ground)
        pack = shared_nature.build(PackSpec("kit-shared-nature", sources, self.output, 2, 80))
        self.assertEqual(len(pack), 194)
        sprites = {sid: sprite for sid, sprite in pack.items() if 80 <= sid < 248}
        self.assertEqual(len(sprites), 140)
        self.assertEqual({i for i in sprites if i < 164}, {i - 84 for i in sprites if i >= 164})
        for base in (80, 164):
            for direction, code in enumerate((4, 12, 36, 28)):
                straight, pivot = sprites[base + code - 1]
                alternate, other = sprites[base + 80 + direction]
                self.assertEqual(pivot, other)
                self.assertNotEqual(straight.getchannel("A"), alternate.getchannel("A"))

    def test_river_layout_validates_edges_and_maps_rail_to_bridge(self) -> None:
        layout = self.root / "grid.inc"
        row = "R" + "W" * 62 + "G"
        layout.write_text('R"(' + "\n".join([row] * 64) + ')"')
        grid = riverside.read_layout(layout)
        self.assertEqual(grid.shape, (66, 66))
        self.assertEqual(list(grid[0, :3]), ["B", "B", "W"])
        self.assertEqual(grid[-1, -1], "G")
        for rows in ([row] * 63, ["X" * 64] * 64, ["G" * 64] + [row] * 63):
            layout.write_text("\n".join(rows))
            with self.assertRaisesRegex(ValueError, "kit-riverside"):
                riverside.read_layout(layout)


if __name__ == "__main__":
    unittest.main()
