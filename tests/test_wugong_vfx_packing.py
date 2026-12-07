from io import BytesIO
import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

from PIL import Image

from tools.eft_viewer import discover_groups, load_animations, resolve_eft_root
from tools.pack_battle_vfx import (
    COMMON_CLIPS,
    FAN,
    PHASES,
    build_common_package,
    build_wugong_package,
    configured_independent_vfx_ids,
    encode,
    encode_clip,
    martial,
    read_legacy_eft_zip,
    read_packaged_clips,
    sprite_light,
    update_common_from_sources,
)


class WugongPackingTests(unittest.TestCase):
    def test_full_flight_packs_into_single_self_contained_zip(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sheet = Image.new('RGBA', (256, 256))
            for i in range(16):
                x, y = i % 4 * 64, i // 4 * 64
                sheet.paste((240, 240, 240, 255), (x + 34, y + 30, x + 48, y + 34))
                sheet.paste((220, 20, 35, 255), (x + 20, y + 19 + i, x + 25, y + 23 + i))
            sheet.save(directory / 'eft461-flight.png')
            Image.new('RGBA', sheet.size).save(directory / 'eft461.png')
            martial(directory, directory, 461, set())
            with ZipFile(directory / '461.zip') as pkg:
                meta = json.loads(pkg.read('vfx.json').decode('utf-8'))
                self.assertEqual(meta['version'], 1)
                self.assertFalse(meta['signature'])
                self.assertEqual(set(meta['phases'].keys()), set(PHASES))
                flight = meta['phases']['flight']
                self.assertEqual(flight['count'], 16)
                for i in range(16):
                    frame = Image.open(BytesIO(pkg.read(f'{flight["start"] + i}.webp'))).convert('RGBA')
                    with self.subTest(i=i):
                        self.assertGreater(frame.getpixel((130, 52))[3], 190)
                        visible_tail = frame.crop((55, 0, 90, 104)).getchannel('A').point(
                            lambda a: 255 if a > 160 else 0).getbbox()
                        self.assertIsNotNone(visible_tail)
                        self.assertAlmostEqual((visible_tail[1] + visible_tail[3]) / 2, (21 + i) * 104 / 64, delta=1)

    def test_visible_ink_determines_light(self):
        sprite = Image.new('RGBA', (32, 32), (255, 0, 0, 0))
        sprite.paste((32, 120, 240, 255), (8, 8, 24, 24))
        self.assertEqual(sprite_light([sprite]), [32, 120, 240])

    def test_impact_only_preserves_existing_phases_wave_and_metadata(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sprite = Image.new('RGBA', (128, 128))
            sprite.paste((50, 200, 80, 255), (8, 8, 120, 120))
            with self.assertRaisesRegex(FileNotFoundError, r'221\.zip must exist'):
                martial(directory, directory, 221, set())
            initial_clips = {
                phase: encode_clip([sprite], (64, 64))
                for phase in (*PHASES, 'strike', 'wave')
            }
            build_wugong_package(
                directory / '221.zip',
                221,
                initial_clips,
                signature=True,
                body_length=150,
                styles={'flight': ((0.65, 1.50), 1.00)},
                light=[204, 169, 108],
            )
            meta_before, clips_before = read_packaged_clips(directory / '221.zip')

            impact_sheet = Image.new('RGBA', (256, 128))
            impact_sheet.paste((240, 180, 60, 255), (16, 16, 240, 112))
            impact_sheet.save(directory / 'eft221-impact.png')
            martial(directory, directory, 221, {FAN}, impact_only=True)

            meta_after, clips_after = read_packaged_clips(directory / '221.zip')
            self.assertTrue(meta_after['signature'])
            self.assertEqual(meta_after['light'], [204, 169, 108])
            self.assertEqual(meta_after['bodyLength'], 150)
            self.assertEqual(meta_after['phases']['flight']['scale'], [0.65, 1.50])
            self.assertIn('strike', meta_after['phases'])
            self.assertIn('wave', meta_after['phases'])
            self.assertEqual(clips_before['cast'], clips_after['cast'])
            self.assertEqual(clips_before['flight'], clips_after['flight'])
            self.assertEqual(clips_before['dissipate'], clips_after['dissipate'])
            self.assertEqual(clips_before['strike'], clips_after['strike'])
            self.assertEqual(clips_before['wave'], clips_after['wave'])
            self.assertNotEqual(clips_before['impact'], clips_after['impact'])

    def test_common_package_bundles_all_named_non_wugong_clips(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sprite = Image.new('RGBA', (32, 32), (100, 150, 200, 255))
            clips = {name: encode_clip([sprite, sprite], (16, 16)) for name, _ in COMMON_CLIPS}
            vfx_dir = directory / 'resource' / 'battle_vfx'
            build_common_package(vfx_dir / 'common.zip', clips)
            meta, loaded = read_packaged_clips(vfx_dir / 'common.zip')
            self.assertEqual(len(meta['clips']), len(COMMON_CLIPS))
            self.assertEqual(set(loaded.keys()), {name for name, _ in COMMON_CLIPS})
            self.assertEqual(resolve_eft_root(directory), vfx_dir.resolve())
            self.assertEqual(discover_groups(vfx_dir), [(-1, vfx_dir / 'common.zip')])
            animations = load_animations(-1, vfx_dir / 'common.zip')
            self.assertEqual(len(animations), len(COMMON_CLIPS))
            self.assertEqual(animations[0].clip_name, COMMON_CLIPS[0][0])
            self.assertEqual(animations[0].slot_count, 2)

    def test_area_fire_only_reencodes_the_source_without_changing_other_clips(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sprite = Image.new('RGBA', (32, 32))
            sprite.paste((240, 70, 20, 170), (4, 4, 28, 28))
            original = BytesIO()
            sprite.save(original, format='WEBP', lossless=True)
            with ZipFile(directory / 'area-fire-original.zip', 'w') as archive:
                archive.writestr('0.webp', original.getvalue())
                archive.writestr('index.txt', '0: 3, -7\n')

            clips = {name: encode_clip([sprite], (0, 0)) for name, _ in COMMON_CLIPS}
            clips['area_fire'] = ([original.getvalue()], [(3, -7)])
            target = directory / 'common.zip'
            build_common_package(target, clips)
            original_metadata, _ = read_packaged_clips(target)

            update_common_from_sources(directory, directory, area_fire_only=True)
            metadata, updated_clips = read_packaged_clips(target)
            self.assertEqual(metadata, original_metadata)
            self.assertEqual(updated_clips, clips | {'area_fire': ([encode(sprite)], [(3, -7)])})
            self.assertIn(b'VP8 ', updated_clips['area_fire'][0][0])

            master = sprite.resize((24, 24), Image.Resampling.LANCZOS)
            lossless = BytesIO()
            master.save(lossless, format='WEBP', lossless=True, exact=True)
            with ZipFile(directory / 'area-fire-lossless.zip', 'w') as archive:
                archive.writestr('0.webp', lossless.getvalue())
                archive.writestr('index.txt', '0: 3, -7\n')
            update_common_from_sources(directory, directory, area_fire_only=True)
            metadata, updated_clips = read_packaged_clips(target)
            self.assertEqual(metadata, original_metadata)
            self.assertEqual(updated_clips, clips | {'area_fire': ([encode(master)], [(3, -7)])})

    def test_legacy_index_ka_anchors_and_partial_phase_style_are_preserved(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sprite = Image.new('RGBA', (64, 64), (80, 140, 220, 255))
            blob = encode(sprite)
            legacy_zip = directory / 'eft011.zip'
            with ZipFile(legacy_zip, 'w') as zf:
                zf.writestr('1.webp', blob)
                zf.writestr('3.webp', blob)
                zf.writestr('index.ka', struct.pack('<hhhhhhhh', 99, 99, 12, -34, 88, 88, 56, 78))
            frames, anchors = read_legacy_eft_zip(legacy_zip)
            self.assertEqual(len(frames), 2)
            self.assertEqual(anchors, [(12, -34), (56, 78)])

            # A vfx.json with only custom alpha on flight must preserve that alpha on --impact-only.
            sheet = Image.new('RGBA', (128, 128))
            sheet.paste((50, 200, 80, 255), (8, 8, 120, 120))
            sheet.save(directory / 'eft461.png')
            martial(directory, directory, 461, set())
            pkg_path = directory / '461.zip'
            with ZipFile(pkg_path, 'r') as zf:
                meta = json.loads(zf.read('vfx.json').decode('utf-8'))
                raw_entries = {name: zf.read(name) for name in zf.namelist()}
            del meta['phases']['flight']['scale']
            meta['phases']['flight']['alpha'] = 0.42
            raw_entries['vfx.json'] = json.dumps(meta).encode('utf-8')
            with ZipFile(pkg_path, 'w') as zf:
                for name, data in raw_entries.items():
                    zf.writestr(name, data)

            martial(directory, directory, 461, set(), impact_only=True)
            meta_after, _ = read_packaged_clips(pkg_path)
            self.assertAlmostEqual(meta_after['phases']['flight']['alpha'], 0.42)

            cfg = directory / 'config'
            cfg.mkdir()
            (cfg / 'chess_combos.yaml').write_text('"特效編號": "317" # comment\n# 特效編號: 999\n', encoding='utf-8')
            (cfg / 'chess_magic_effects.yaml').write_text('絕招: []\n', encoding='utf-8')
            self.assertEqual(configured_independent_vfx_ids(cfg), {317})
