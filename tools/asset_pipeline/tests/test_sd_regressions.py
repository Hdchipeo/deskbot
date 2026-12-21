"""Regressions from the macOS SD audit. Run with uv run python -m unittest discover -s tests."""
import hashlib
import http.client
import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest
from http.server import ThreadingHTTPServer
from unittest.mock import patch

from PIL import Image, ImageDraw, ImageSequence
from deskbot_assets.gif_pipeline import normalize_gif
from deskbot_assets.media_designer import GIF_SPECS, _render_gif_frames
from deskbot_assets.manifest_builder import build_sd_bundle, verify_sd_bundle, load_scenario_codec
from deskbot_assets.sprite_pipeline import encode_lvgl9_bin

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'scenario_studio'))
import server


class SdRegressions(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.src = self.root / 'scenarios'
        self.src.mkdir()
        self.bundle = self.root / 'bundle'
        self.codec = load_scenario_codec()

    def fixture(self):
        sp = self.bundle / 'media/sprites/cup.bin'
        sp.parent.mkdir(parents=True)
        sp.write_bytes(encode_lvgl9_bin(Image.new('RGBA', (8, 8), 'red')))
        sc = {'name': 'coffee', 'category': 'food', 'duration_ms': 1000, 'props': [], 'eye_keys': [],
              'media_asset': 'sprites/cup.bin', 'audio_keys': []}
        (self.src / 'coffee.deskbot.json').write_text(json.dumps(sc))
        build_sd_bundle(self.src, self.bundle)
        return sp

    def test_frame_cap_preserves_duration(self):
        frames = []
        for i in range(100):
            im = Image.new('RGB', (32, 32), (i * 2, 40, 120))
            ImageDraw.Draw(im).rectangle((i % 24, 0, i % 24 + 4, 30), fill='white')
            frames.append(im)
        source, target = self.root / 'source.gif', self.root / 'target.gif'
        for delays in ([100] * 100, [20, 180] * 50):
            frames[0].save(source, save_all=True, append_images=frames[1:], duration=delays, loop=0)
            normalize_gif(source, target, max_frames=60)
            with Image.open(target) as im:
                self.assertLessEqual(im.n_frames, 60)
                self.assertEqual(sum(fr.info['duration'] for fr in ImageSequence.Iterator(im)), sum(delays))

    def test_static_gif_preserves_delay(self):
        source, target = self.root / 'still.gif', self.root / 'target.gif'
        Image.new('RGB', (16, 16), 'red').save(source, duration=1700)
        normalize_gif(source, target)
        with Image.open(target) as im:
            self.assertEqual(im.n_frames, 1)
            self.assertEqual(im.info['duration'], 1700)

    def test_missing_sprite_is_rejected_even_with_stale_empty_missing_refs(self):
        sp = self.fixture()
        self.assertTrue(verify_sd_bundle(self.bundle)[0])
        sp.unlink()
        ok, errors = verify_sd_bundle(self.bundle)
        self.assertFalse(ok)
        self.assertTrue(any('coffee -> sprites/cup.bin' in e for e in errors), errors)

    def test_export_preserves_asset_inventory_and_is_idempotent(self):
        self.fixture()
        sound = self.bundle / 'sounds/sfx/tone.wav'
        sound.parent.mkdir(parents=True, exist_ok=True)
        sound.write_bytes(b'fixture inventory only')
        self.codec.export_sd_bundle(self.src, self.bundle)
        m1 = json.loads((self.bundle / 'deskbot.json').read_text())
        self.codec.export_sd_bundle(self.src, self.bundle)
        m2 = json.loads((self.bundle / 'deskbot.json').read_text())
        self.assertEqual(m1, m2)
        self.assertEqual(m1['sprite_count'], 1)
        self.assertEqual(m1['sound_file_count'], 1)
        self.assertEqual(m1['audio_files'], ['sounds/sfx/tone.wav'])
        self.assertEqual(m1['missing_refs'], [])

    def test_manifest_counts_are_checked(self):
        self.fixture()
        p = self.bundle / 'deskbot.json'
        m = json.loads(p.read_text()); m['scenario_count'] = 900
        p.write_text(json.dumps(m))
        self.assertFalse(verify_sd_bundle(self.bundle)[0])

    def test_asset_paths_cannot_escape_bundle(self):
        self.fixture()
        outside = self.root / 'private.bin'; outside.write_bytes(b'not an asset')
        (self.bundle / 'media/link.bin').symlink_to(outside)
        self.assertIsNone(self.codec.resolve_bundle_asset(self.bundle, '../private.bin'))
        self.assertIsNone(self.codec.resolve_bundle_asset(self.bundle, str(outside)))
        self.assertIsNone(self.codec.resolve_bundle_asset(self.bundle, 'link.bin'))

    def test_named_gif_motifs_are_distinct_and_reproducible(self):
        hashes = {}
        for cat, names in GIF_SPECS.items():
            for name in names:
                frames = _render_gif_frames(cat, name)
                digest = hashlib.sha256(b''.join(fr.tobytes() for fr in frames)).hexdigest()
                self.assertNotIn(digest, hashes, (name, hashes.get(digest)))
                hashes[digest] = name
        self.assertEqual(len(hashes), 108)
        for name in ('sus_eyes', 'loading_brain', 'new_year_fireworks'):
            cat = 'holiday' if name.startswith('new_year') else 'meme'
            self.assertEqual([fr.tobytes() for fr in _render_gif_frames(cat, name)],
                             [fr.tobytes() for fr in _render_gif_frames(cat, name)])

    def test_studio_nested_list_read_and_save(self):
        (self.src / 'daily').mkdir()
        sc = {'name': 'coffee', 'category': 'food', 'duration_ms': 1000}
        path = self.src / 'daily/coffee.deskbot.json'; path.write_text(json.dumps(sc))
        (self.src / 'dist').mkdir()
        (self.src / 'dist/hidden.deskbot.json').write_text(json.dumps(sc))
        class Udp:
            def send(self, payload): return len(payload)
        with patch.object(server, 'SCENARIOS_DIR', self.src), patch.object(server, 'REPO_ROOT', self.root):
            httpd = ThreadingHTTPServer(('127.0.0.1', 0), server.make_handler(Udp()))
            worker = threading.Thread(target=httpd.serve_forever, daemon=True); worker.start()
            self.addCleanup(httpd.server_close)
            try:
                conn = http.client.HTTPConnection(*httpd.server_address)
                conn.request('GET', '/api/scenarios'); res = conn.getresponse()
                self.assertEqual(json.loads(res.read())['scenarios'][0]['file'], 'daily/coffee.deskbot.json')
                conn.request('GET', '/api/scenarios/daily%2Fcoffee.deskbot.json'); res = conn.getresponse()
                self.assertEqual(res.status, 200); self.assertEqual(json.loads(res.read())['name'], 'coffee')
                conn.request('POST', '/api/scenarios/save', json.dumps({**sc, 'duration_ms': 1200, 'source_file': 'daily/coffee.deskbot.json'}))
                res = conn.getresponse(); self.assertEqual(res.status, 200); res.read()
                self.assertFalse((self.src / 'coffee.deskbot.json').exists())
                saved = json.loads(path.read_text())
                self.assertEqual(saved['duration_ms'], 1200)
                self.assertNotIn('source_file', saved)
                conn.request('GET', '/api/scenarios/..%2Fprivate'); res = conn.getresponse()
                self.assertEqual(res.status, 400); res.read(); conn.close()
            finally:
                httpd.shutdown(); worker.join()


if __name__ == '__main__':
    unittest.main()
