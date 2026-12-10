"""Picture "Fill" (DM_PICTURE_FIT=fill) stays in this fork. Upstream removed it on 2026-12-02 (82890e3a6) and Git merges that without a conflict, so this fails when a merge takes any
part of it away: the launcher's setting, the Mac's present and mouse, the iPhone's layout and in-game menu, the documented switch"""
from pathlib import Path
import sys, tempfile, unittest
from unittest.mock import patch
REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / 'dm/games'))
import settings


class PictureFill(unittest.TestCase):
    def test_every_launcher_offers_it(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(settings.nacp, 'languages', return_value=['en-US']):
            (Path(tmp) / 'main.fixups.tsv').write_text('')
            for platform in ('mac', 'ios'):
                with self.subTest(platform=platform), patch.dict(settings.os.environ, {'SETTINGS_PLATFORM': platform}):
                    rows = [s for s in settings.build('010056B015FE8000', tmp, 'unused')['settings'] if s['env'] == 'DM_PICTURE_FIT']
                    self.assertEqual([(s['kind'], s['default'], s['options']) for s in rows], [('choice', 'fit', [['fit', 'Fit'], ['fill', 'Fill']])])

    def test_the_code_behind_it_is_there(self):
        for path, parts in {
            'dm/gfx/nvn/nvn_mtl.m': ['getenv("DM_PICTURE_FIT")', 'present_fill_on()', 'static void present_cover('],      # the Mac's picture
            'dm/host/front_mac.m': ['getenv("DM_PICTURE_FIT")'],                                                          # the mouse on it
            'dm/ios/Sources/DmLayout.h': ['dm_picture_fill('],
            'dm/ios/Sources/front_ios.m': ['dm_picture_fill(getenv("DM_PICTURE_FIT"))', 'strcmp(env, "DM_PICTURE_FIT")'],  # the start, the in-game menu
            'dm/gfx/tests/t_present_crop.m': ['g_present_fill'],                                                          # the picture's own check
            'docs/env_switches.tsv': ['\nDM_PICTURE_FIT\t'],
        }.items():
            text = (REPO / path).read_text(encoding='utf-8')
            for part in parts:
                with self.subTest(file=path, part=part): self.assertIn(part, text)


if __name__ == '__main__':
    unittest.main()
