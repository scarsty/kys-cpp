from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from PIL import Image

from tools.pack_battle_vfx import FAN, PHASES, martial, pack, packed_families, runtime_table, sprite_light


class WugongPackingTests(unittest.TestCase):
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
