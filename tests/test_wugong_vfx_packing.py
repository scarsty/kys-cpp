from io import BytesIO
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

from PIL import Image

from tools.pack_battle_vfx import FAN, PHASES, martial, pack, packed_families, runtime_table, sprite_light


class WugongPackingTests(unittest.TestCase):
    def test_full_flight_keeps_each_thread_pose_and_the_fixed_needle(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sheet = Image.new('RGBA', (256, 256))
            for i in range(16):
                x, y = i % 4 * 64, i // 4 * 64
                sheet.paste((240, 240, 240, 255), (x+34, y+30, x+48, y+34))
                sheet.paste((220, 20, 35, 255), (x+20, y+19+i, x+25, y+23+i))
            sheet.save(directory / 'eft461-flight.png')
            Image.new('RGBA', sheet.size).save(directory / 'eft461.png')
            martial(directory, directory, 461, set(), {})
            with ZipFile(directory / 'eft461.zip') as flight:
                for i in range(16):
                    frame = Image.open(BytesIO(flight.read(f'{i}.webp'))).convert('RGBA')
                    with self.subTest(i=i):
                        self.assertGreater(frame.getpixel((130, 52))[3], 190)
                        visible_tail = frame.crop((55, 0, 90, 104)).getchannel('A').point(
                            lambda a: 255 if a > 160 else 0).getbbox()
                        self.assertIsNotNone(visible_tail)
                        self.assertAlmostEqual((visible_tail[1]+visible_tail[3])/2, (21+i)*104/64, delta=1)

    def test_visible_ink_determines_light(self):
        sprite = Image.new('RGBA', (32, 32), (255, 0, 0, 0))
        sprite.paste((32, 120, 240, 255), (8, 8, 24, 24))
        self.assertEqual(sprite_light([sprite]), (32, 120, 240))

    def test_repacking_preserves_wave_and_rejects_overlapping_family(self):
        with TemporaryDirectory() as temp:
            directory = Path(temp)
            sprite = Image.new('RGBA', (128, 128))
            sprite.paste((50, 200, 80, 255), (8, 8, 120, 120))
            sprite.save(directory / 'eft461.png')
            for offset, phase in enumerate(PHASES):
                pack(directory, 460 + offset, [sprite], (64, 64), f'old-name.png/{phase}')
            pack(directory, 500, [sprite], (64, 64), 'old-name.png/wave-front; ridge')
            martial(directory, directory, 461, {FAN}, packed_families(directory))
            existing = packed_families(directory)
            self.assertEqual(existing[461]['wave'], 500)
            self.assertIn('WUGONG_FAMILY(Eft461, 460, 500,', runtime_table(directory))

            sprite.save(directory / 'eft499.png')
            with self.assertRaisesRegex(ValueError, '500'):
                martial(directory, directory, 499, {FAN}, existing)
            self.assertFalse((directory / 'eft498.zip').exists())
