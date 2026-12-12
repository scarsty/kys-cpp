from io import BytesIO
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

from PIL import Image

from tools.eft_viewer import discover_groups, load_animations, resolve_eft_root
from tools.pack_battle_vfx import (
    COMMON_CLIPS,
    CHAIN,
    FAN,
    PHASES,
    build_common_package,
    build_wugong_package,
    configured_independent_vfx_ids,
    encode,
    encode_clip,
    martial,
    painted_clips,
    read_clip_source,
    read_packaged_clips,
    sprite_light,
    update_common_from_sources,
)


class WugongPackingTests(unittest.TestCase):
    def test_painted_clips_keep_unrelated_frames_and_anchors(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sprite = Image.new('RGBA', (32, 32), (25, 100, 140, 255))
            clips = {phase: encode_clip([sprite], (11, 9)) for phase in (*PHASES, 'wave')}
            sheet = Image.new('RGBA', (256, 256))
            for row in range(4):
                for col in range(4):
                    x, y = col * 64, row * 64
                    sheet.paste((30, 180, 80, 255), (x + 12, y + 18, x + 52, y + 44))
            sheet.save(directory / 'strike-brushes-bold.png')
            chain = Image.new('RGBA', (256, 256))
            chain.paste((241, 160, 15, 255), (8, 16, 194, 22))
            chain.paste((255, 240, 80, 255), (215, 12, 233, 26))
            chain.save(directory / 'chain-forms-a.png')
            sheet.crop((0, 0, 256, 192)).save(directory / 'strike-contacts.png')
            for eft, phase, count, anchor in ((394, 'link', 1, (255, 24)),
                                                (513, 'strike', 10, (47, 32)),
                                                (382, 'flight', 16, (141, 60))):
                with self.subTest(eft=eft):
                    path = directory / f'{eft}.zip'
                    build_wugong_package(path, eft, clips, body_length=21)
                    martial(directory, directory, eft, {CHAIN} if phase == 'link' else set(), brushes_only=True)
                    meta, packed = read_packaged_clips(path)
                    changed = {phase, 'spark' if phase == 'link' else 'impact'}
                    for name in clips.keys() - changed:
                        self.assertEqual(packed[name], clips[name])
                    frames, anchors = packed[phase]
                    self.assertEqual(anchors, [anchor] * count)
                    self.assertEqual(meta['bodyLength'], anchor[0] if phase == 'flight' else 21)
                    self.assertEqual(meta['phases'][phase]['count'], count)
                    self.assertIn(b'VP8 ', frames[0])
                    if phase == 'link':
                        strip = Image.open(BytesIO(frames[0])).convert('RGBA')
                        self.assertGreater(strip.getpixel(anchor)[3], 200)
                        self.assertEqual(strip.getpixel((240, 0))[3], 0)
                        self.assertGreater(meta['light'][0], meta['light'][2])
                        sparks, centers = packed['spark']
                        self.assertEqual(centers, [(23, 18)])
                        self.assertEqual(meta['sparkTurns'], .5)
                        spark = Image.open(BytesIO(sparks[0])).convert('RGBA')
                        self.assertGreater(spark.getpixel(centers[0])[3], 200)
                        self.assertEqual(spark.getpixel((0, 0))[3], 0)
                    else:
                        self.assertEqual(len(packed['impact'][0]), 16)
                    self.assertEqual(len(load_animations(eft, path)), len(packed))

    def test_claw_attack_and_contact_share_a_palette_on_full_and_partial_repack(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sheet = Image.new('RGBA', (256, 128))
            for x in range(0, 256, 64):
                sheet.paste((24, 92, 212, 255), (x + 12, 20, x + 48, 46))
                sheet.paste((64, 158, 250, 255), (x + 15, 88, x + 45, 112))
            sheet.save(directory / 'white-bone-claw.png')
            Image.new('RGBA', (256, 256)).save(directory / 'eft585.png')
            path = directory / '585.zip'
            martial(directory, directory, 585, set())
            meta, clips = read_packaged_clips(path)
            self.assertGreater(meta['light'][2], meta['light'][0] * 2)
            for phase, anchor, count in [('strike', (51, 36), 10), ('impact', (46, 72), 16)]:
                frames, anchors = clips[phase]
                self.assertEqual(anchors, [anchor] * count)
                r, g, b, a = Image.open(BytesIO(frames[0])).convert('RGBA').getpixel(anchor)
                self.assertTrue(b > g > r)
                self.assertGreater(a, 200)
            (directory / 'eft585.png').unlink()
            for mode in [{'impact_only': True}, {'brushes_only': True}]:
                martial(directory, directory, 585, set(), **mode)
                self.assertEqual(read_packaged_clips(path), (meta, clips))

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

    def test_shared_art_rebuilds_all_forms_and_preserves_the_fan(self):
        with TemporaryDirectory() as temp:
            source = Path(temp)
            sheet = Image.new('RGBA', (288, 576))
            for y in range(0, 576, 96):
                for x in range(0, 288, 96):
                    sheet.paste((205, 160, 80, 255), (x + 8, y + 24, x + 90, y + 72))
            for name in ('melee-forms', 'flight-forms-a', 'contact-forms-a'):
                sheet.save(source / f'{name}.png')
            chain = Image.new('RGBA', (256, 256))
            chain.paste((200, 120, 88, 255), (8, 229, 249, 237))
            chain.save(source / 'chain-forms-b.png')
            original = {p: encode_clip([sheet], (73, 16)) for p in (*PHASES, 'wave')}
            path = source / '241.zip'
            build_wugong_package(path, 241, original)
            martial(source, source, 241, {0, 4, CHAIN}, brushes_only=True)
            meta, clips = read_packaged_clips(path)
            self.assertEqual(meta['sparkTurns'], -.5)
            self.assertEqual(set(clips), set(original) | {'link', 'spark', 'strike'})
            for phase in ('wave', 'cast', 'dissipate'):
                self.assertEqual(clips[phase], original[phase])
            for phase in ('strike', 'flight', 'impact'):
                frames, anchors = clips[phase]
                self.assertGreater(len(set(frames)), 1)
                self.assertEqual(len(set(anchors)), 1)
            self.assertEqual(meta['bodyLength'], clips['flight'][1][0][0])
            martial(source, source, 241, {0, 4, CHAIN}, impact_only=True)
            self.assertEqual(read_packaged_clips(path), (meta, clips))

    def test_signature_packs_from_source_without_a_seeded_output(self):
        with TemporaryDirectory() as temp:
            source = Path(temp)
            dest = source / 'output'
            sheet = Image.new('RGBA', (288, 576))
            sheet.paste((224, 165, 60, 255), (6, 25, 92, 82))
            sheet.save(source / 'flight-forms-a.png')
            sheet.save(source / 'contact-forms-a.png')
            clips = {p: encode_clip([sheet], (13, 15)) for p in (*PHASES, 'strike')}
            build_wugong_package(source / 'signature/221.zip', 221, clips, signature=True)
            martial(source, dest, 221, {0})
            meta, rebuilt = read_packaged_clips(dest / '221.zip')
            self.assertTrue(meta['signature'])
            self.assertEqual(meta['bodyLength'], 150)
            self.assertEqual(meta['phases']['flight']['scale'], [.65, .46])
            self.assertEqual(rebuilt['strike'], clips['strike'])
            self.assertNotEqual(rebuilt['flight'], clips['flight'])

    def test_ring_crest_repeats_and_stays_on_the_collision_radius(self):
        with TemporaryDirectory() as temp:
            source = Path(temp)
            strip = Image.new('RGBA', (400, 656))
            strip.paste((32, 182, 248, 255), (3, 56, 197, 70))
            strip.save(source / 'wave-forms.png')
            frames, anchors = painted_clips(source, 269)['wave']
            self.assertEqual(anchors, [(32, 256)])
            mask = Image.open(BytesIO(frames[0])).getchannel('A')
            self.assertGreater(mask.crop((32, 0, 33, 512)).getextrema()[0], 240)
            self.assertEqual(mask.crop((0, 0, 10, 512)).getextrema()[1], 0)

    def test_meridian_registers_one_stroke_and_an_immediate_compact_contact(self):
        with TemporaryDirectory() as temp:
            source = Path(temp)
            sheet = Image.new('RGBA', (1254, 1254))
            for y in (198, 508, 816, 1100):
                sheet.paste((12, 228, 105, 255), (50, y - 12, 1210, y + 12))
            sheet.save(source / 'meridian.png')
            contacts = Image.new('RGBA', (256, 384))
            contacts.paste((32, 210, 145, 255), (80, 144, 112, 176))
            contacts.save(source / 'contact-forms-a.png')
            clips = painted_clips(source, 226, required=True)
            frames, anchors = clips['flight']
            self.assertEqual(anchors, [(180, 44)] * 8)
            for frame in frames:
                mask = Image.open(BytesIO(frame)).getchannel('A')
                self.assertGreater(mask.getpixel((95, 44)), 200)
                self.assertLess(mask.getbbox()[3] - mask.getbbox()[1], 20)
            bursts, centers = clips['impact']
            self.assertEqual(centers[0], (29, 29))
            for frame in bursts[:2]:
                self.assertGreater(Image.open(BytesIO(frame)).convert('RGBA').getpixel(centers[0])[3], 240)

    def test_impact_only_preserves_existing_phases_wave_and_metadata(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sprite = Image.new('RGBA', (128, 128))
            sprite.paste((50, 200, 80, 255), (8, 8, 120, 120))
            with self.assertRaisesRegex(FileNotFoundError, r'Missing signature source .*221\.zip'):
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
            clips = {name: encode_clip([sprite, sprite], (16, 16)) for name in COMMON_CLIPS}
            vfx_dir = directory / 'resource' / 'battle_vfx'
            build_common_package(vfx_dir / 'common.zip', clips)
            meta, loaded = read_packaged_clips(vfx_dir / 'common.zip')
            self.assertEqual(len(meta['clips']), len(COMMON_CLIPS))
            self.assertEqual(set(loaded.keys()), set(COMMON_CLIPS))
            self.assertEqual(resolve_eft_root(directory), vfx_dir.resolve())
            self.assertEqual(discover_groups(vfx_dir), [(-1, vfx_dir / 'common.zip')])
            animations = load_animations(-1, vfx_dir / 'common.zip')
            self.assertEqual(len(animations), len(COMMON_CLIPS))
            self.assertEqual(animations[0].clip_name, COMMON_CLIPS[0])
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

            clips = {name: encode_clip([sprite], (0, 0)) for name in COMMON_CLIPS}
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

    def test_common_builds_from_named_sources_and_preserves_death_blast(self):
        with TemporaryDirectory() as temp:
            source = Path(temp)
            destination = source / 'output'
            (source / 'common').mkdir()
            blob = encode(Image.new('RGBA', (24, 32), (48, 112, 210, 191)))
            for name in COMMON_CLIPS:
                with ZipFile(source / 'common' / f'{name}.zip', 'w') as archive:
                    archive.writestr('0.webp', blob)
                    archive.writestr('index.txt', '0: -8, 36\n1: 4, 33\n')
                    if name == 'death_blast':
                        archive.writestr('1.webp', blob)
            update_common_from_sources(source, destination)
            _, clips = read_packaged_clips(destination / 'common.zip')
            self.assertEqual(clips['death_blast'], ([blob, blob], [(-8, 36), (4, 33)]))
            self.assertEqual(clips['death_blast'], read_clip_source(source / 'common/death_blast.zip'))

    def test_partial_phase_style_is_preserved(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)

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
