import tempfile
import unittest
from pathlib import Path
from PIL import Image, ImageSequence
from deskbot_assets.gif_pipeline import normalize_gif
from deskbot_assets.graphics_preview import ASSETS, COLORS, neon_svg, raster, reaction_frames, build_preview
from deskbot_assets.sprite_pipeline import encode_lvgl9_bin, decode_lvgl9_bin_header


class GraphicsPreviewTests(unittest.TestCase):
    def test_neon_raster_alpha_and_lvgl_format(self):
        svg = neon_svg(ASSETS / 'neon/source/coffee.svg', COLORS['amber'])
        image = raster(svg)
        self.assertEqual(image.size, (120, 120))
        self.assertEqual(image.getchannel('A').getextrema()[0], 0)
        self.assertGreater(image.getchannel('A').getextrema()[1], 180)
        self.assertEqual(decode_lvgl9_bin_header(encode_lvgl9_bin(image))['cf'], 0x14)

    def test_reaction_card_preserves_time_and_opaque_background(self):
        with tempfile.TemporaryDirectory() as t:
            path = Path(t) / 'source.gif'
            frames = [Image.new('RGB', (100, 40), color) for color in ('red', 'blue')]
            frames[0].save(path, save_all=True, append_images=frames[1:], duration=[100, 300])
            cards, durations = reaction_frames(path)
            self.assertEqual(durations, [100, 300])
            self.assertTrue(all(card.size == (300, 300) for card in cards))
            self.assertEqual(cards[0].getpixel((0, 0)), (0, 0, 0))
            self.assertEqual(cards[0].getpixel((150, 150)), (255, 0, 0))
            smaller, _ = reaction_frames(path, content_size=260)
            self.assertEqual(smaller[0].size, (300, 300))
            self.assertEqual(smaller[0].getpixel((150, 40)), (0, 0, 0))

    def test_svg_rejects_external_content(self):
        with tempfile.TemporaryDirectory() as t:
            path = Path(t) / 'external.svg'
            path.write_text('<svg xmlns="http://www.w3.org/2000/svg"><image href="https://example.com/a.png"/></svg>')
            with self.assertRaises(ValueError): neon_svg(path, COLORS['cyan'])

    def test_reaction_delta_frames_keep_the_opaque_mat(self):
        with tempfile.TemporaryDirectory() as t:
            source, target = Path(t)/'raw.gif', Path(t)/'out.gif'
            frames=[]
            for color in ('red','blue','green'):
                im=Image.new('RGB',(100,100),'black')
                from PIL import ImageDraw
                ImageDraw.Draw(im).rectangle((30,30,70,70),fill=color)
                frames.append(im)
            frames[0].save(source,save_all=True,append_images=frames[1:],duration=100,disposal=2)
            normalize_gif(source,target,preset='reaction')
            with Image.open(target) as gif:
                for frame in ImageSequence.Iterator(gif):
                    self.assertEqual(frame.disposal_method,2)
                    self.assertEqual(frame.tile[0][1],(0,0,100,100))
                    self.assertIsNone(getattr(frame,'_frame_transparency',None))
                    self.assertEqual(frame.convert('RGBA').getchannel('A').getextrema(),(255,255))

    def test_candidate_cannot_overwrite_baseline(self):
        with tempfile.TemporaryDirectory() as t:
            base = Path(t) / 'bundle'; base.mkdir()
            for out in (base, base / 'nested', base.parent):
                with self.assertRaises(ValueError): build_preview(base, out)


if __name__ == '__main__': unittest.main()
