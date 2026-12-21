import tempfile
import unittest
from pathlib import Path
from PIL import Image, ImageDraw, ImageSequence
from deskbot_assets.story_pack import catalog, scenario, validate_story, render_story_frame
from deskbot_assets.graphics_preview import reaction_frames
from deskbot_assets.gif_pipeline import normalize_gif
from deskbot_assets.manifest_builder import load_scenario_codec


class StoryPackTests(unittest.TestCase):
    def test_all_eighty_acts_survive_codec_and_respect_motion_limits(self):
        codec=load_scenario_codec()
        stories=catalog()
        self.assertEqual(len(stories),10)
        self.assertEqual(len({s['name'] for s in stories}),10)
        for story in stories:
            validate_story(story)
            src=scenario(story);dst=codec.decode_dbs(codec.encode_dbs(src))
            self.assertFalse(dst['loop'])
            self.assertEqual(dst['duration_ms'],64000)
            self.assertEqual(dst['bg_media_asset'],src['bg_media_asset'])
            for key in ('eye_keys','motion_keys','audio_keys'):
                self.assertEqual(len(dst[key]),8)
                self.assertEqual([k['t_ms'] for k in dst[key]],list(range(0,64000,8000)))
            self.assertGreaterEqual(len({b['effect'] for b in story['beats']}),4)
            self.assertGreaterEqual(len({b['emotion'] for b in story['beats']}),4)

    def test_fullscreen_crop_reaches_every_edge_and_keeps_duration(self):
        with tempfile.TemporaryDirectory() as temp:
            src=Path(temp)/'src.gif';out=Path(temp)/'out.gif'
            frames=[Image.new('RGB',(600,300),c) for c in ('red','blue')]
            frames[0].save(src,save_all=True,append_images=frames[1:],duration=[100,300])
            full,delays=reaction_frames(src,466,fullscreen=True)
            self.assertEqual(delays,[100,300])
            self.assertEqual(full[0].size,(466,466))
            self.assertEqual(full[0].getpixel((0,0)),(255,0,0))
            self.assertEqual(full[0].getpixel((465,465)),(255,0,0))
            full[0].save(src,save_all=True,append_images=full[1:],duration=delays)
            normalize_gif(src,out,preset='fullscreen')
            with Image.open(out) as gif:
                self.assertEqual(gif.size,(466,466))
                self.assertEqual(sum(f.info['duration'] for f in ImageSequence.Iterator(gif)),400)
                for f in ImageSequence.Iterator(gif):
                    self.assertEqual(f.convert('RGBA').getchannel('A').getextrema(),(255,255))

    def test_story_animation_changes_within_act_and_keeps_face_area_clear(self):
        story=catalog()[0]
        a=render_story_frame(story,2000);b=render_story_frame(story,2500)
        self.assertNotEqual(a.tobytes(),b.tobytes())
        for frame in (a,b):
            self.assertEqual(frame.size,(466,466))
            self.assertEqual(frame.crop((100,200,366,320)).getbbox(),None)

    def test_caption_reframing_keeps_the_words_inside_round_mask(self):
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/'caption.gif'
            src=Image.new('RGB',(400,400),'black')
            ImageDraw.Draw(src).rectangle((30,355,370,380),fill='white')
            src.save(path,duration=100)
            frames,_=reaction_frames(path,466,fullscreen=True,safe_caption=True)
            white=0
            for y in range(466):
                for x in range(466):
                    if min(frames[0].getpixel((x,y)))>245:
                        white+=1
                        self.assertLessEqual((x-232.5)**2+(y-232.5)**2,232.5**2)
            self.assertGreater(white,1000)


if __name__=='__main__':unittest.main()
