import unittest

from tools.pack_battle_vfx import runtime_table


class WugongCatalogTests(unittest.TestCase):
    def test_a_new_family_cannot_overwrite_another_familys_wave(self):
        entries = {
            'first-art': {'first': 460, 'light': 'ffee00', 'wave': [500, 'fan']},
            'next-art': {'first': 498, 'light': '0088ff'},
        }
        for families in (entries, dict(reversed(entries.items()))):
            with self.subTest(order=list(families)), self.assertRaisesRegex(ValueError, '500'):
                runtime_table({'families': families, 'appearances': {'Standard': {'flight': [1, 1, 1]}}})
