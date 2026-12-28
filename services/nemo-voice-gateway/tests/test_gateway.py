import asyncio
import json
import time
import unittest
from unittest.mock import patch
from websockets.asyncio.client import connect
from websockets.exceptions import ConnectionClosed, InvalidStatus
from nemo_gateway.codec import Codec, pack_frame, unpack_frame
from nemo_gateway.providers import GeminiProvider, MockProvider, ProviderError
from nemo_gateway.server import Gateway, Config, derive_device_token

TOKEN = 'test-only-token-at-least-24-characters'


class CodecTest(unittest.TestCase):
    def test_roundtrip(self):
        for rate in (16000, 24000):
            with Codec(rate, True) as enc, Codec(rate, False) as dec:
                frame = bytes(rate * 60 // 1000 * 2)
                packet = enc.encode(frame)
                self.assertEqual(len(dec.decode(packet)), len(frame))
                for ver in (1, 2, 3):
                    self.assertEqual(unpack_frame(ver, pack_frame(ver, packet, 123)), packet)

    def test_bad_header(self):
        for ver in (2, 3):
            with self.assertRaises(ValueError):
                unpack_frame(ver, b'x')
        with self.assertRaises(ValueError):
            unpack_frame(2, pack_frame(2, b'xyz') + b'z')


class IntegrationTest(unittest.IsolatedAsyncioTestCase):
    async def _start_gateway(self, cfg, factory=None):
        gw = Gateway(cfg, provider_factory=factory)
        srv = await gw.serve().__aenter__()
        url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'
        return gw, srv, url

    async def _stop_gateway(self, srv):
        srv.close()
        await srv.wait_closed()

    async def asyncSetUp(self):
        self.gateway, self.server, self.url = await self._start_gateway(
            Config(TOKEN, port=0, idle_seconds=2, max_seconds=15, tts_start_lead_ms=40)
        )

    async def asyncTearDown(self):
        await self._stop_gateway(self.server)

    def connect(self, token=TOKEN, url=None, extra_headers=None):
        headers = {'Authorization': 'Bearer ' + token}
        if extra_headers:
            headers.update(extra_headers)
        return connect(url or self.url, additional_headers=headers)

    async def hello(self, ws, version=1, frame_duration=60):
        await ws.send(json.dumps({
            'type': 'hello',
            'transport': 'websocket',
            'version': version,
            'audio_params': {
                'format': 'opus',
                'sample_rate': 16000,
                'channels': 1,
                'frame_duration': frame_duration,
            },
        }))
        ret = json.loads(await ws.recv())
        self.assertEqual(ret['audio_params']['sample_rate'], 24000)
        self.assertEqual(ret['version'], version)
        return ret['session_id']

    async def _wait_idle_slot(self, gw):
        deadline = time.monotonic() + 2
        while gw.active and time.monotonic() < deadline:
            await asyncio.sleep(0.01)
        self.assertFalse(gw.active)

    async def test_auth(self):
        with self.assertRaises(InvalidStatus) as exc:
            async with self.connect('invalid'):
                pass
        self.assertEqual(exc.exception.response.status_code, 401)

    async def test_device_allowlist(self):
        gw, srv, url = await self._start_gateway(
            Config(TOKEN, port=0, idle_seconds=2, max_seconds=10, device_allowlist=('DB-001',))
        )
        try:
            with self.assertRaises(InvalidStatus) as exc:
                async with self.connect(url=url, extra_headers={'Device-Id': 'OTHER'}):
                    pass
            self.assertEqual(exc.exception.response.status_code, 403)

            async with self.connect(url=url, extra_headers={'X-Nemo-Device-Id': 'DB-001'}) as ws:
                await self.hello(ws)
            await self._wait_idle_slot(gw)

            async with self.connect(url=url, extra_headers={'Device-Id': 'DB-001'}) as ws:
                await self.hello(ws)
        finally:
            await self._stop_gateway(srv)

    async def test_roundtrip_each_version(self):
        for version in (1, 2, 3):
            async with self.connect() as ws:
                session = await self.hello(ws, version)
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    for _ in range(3):
                        await ws.send(pack_frame(version, enc.encode(bytes(1920))))
                await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))
                events = []
                samples = 0
                tts_start_at = None
                first_bin_at = None
                with Codec(24000, False) as dec:
                    while True:
                        m = await asyncio.wait_for(ws.recv(), 3)
                        if isinstance(m, bytes):
                            if first_bin_at is None:
                                first_bin_at = time.monotonic()
                            self.assertIn(('tts', 'start'), events)
                            self.assertNotIn(('tts', 'stop'), events)
                            samples += len(dec.decode(unpack_frame(version, m)))
                        else:
                            d = json.loads(m)
                            ev = (d['type'], d.get('state'))
                            if ev == ('tts', 'start'):
                                tts_start_at = time.monotonic()
                            events.append(ev)
                            if ev == ('tts', 'stop'):
                                break
                self.assertEqual(samples, 8640)
                self.assertIn(('stt', None), events)
                self.assertIn(('tts', 'sentence_start'), events)
                self.assertLess(events.index(('tts', 'sentence_start')), events.index(('tts', 'stop')))
                self.assertIsNotNone(tts_start_at)
                self.assertIsNotNone(first_bin_at)
                self.assertGreaterEqual((first_bin_at - tts_start_at) * 1000, 28)
            await self._wait_idle_slot(self.gateway)

    async def test_abort_in_session_keeps_ws_and_blocks_stale_audio(self):
        gw, srv, url = await self._start_gateway(
            Config(TOKEN, port=0, idle_seconds=5, max_seconds=15, pacing_enabled=True, pacing_burst_frames=1, tts_start_lead_ms=10),
            factory=lambda: MockProvider(tone_ms=1500, text='First long turn. Second sentence.'),
        )
        try:
            async with self.connect(url=url) as ws:
                session = await self.hello(ws, 2)
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920))))
                await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))

                # Receive tts.start and 2 audio frames, then barge in with abort.
                got_bin = 0
                while got_bin < 2:
                    m = await asyncio.wait_for(ws.recv(), 2)
                    if isinstance(m, bytes):
                        got_bin += 1
                await ws.send(json.dumps({
                    'type': 'abort', 'reason': 'wake_word_detected', 'session_id': session
                }))
                while True:
                    m = await asyncio.wait_for(ws.recv(), 1)
                    if isinstance(m, str):
                        d = json.loads(m)
                        if d.get('type') == 'tts' and d.get('state') == 'stop':
                            break
                    else:
                        # At most 1 in-flight packet may already have been written before abort was processed.
                        got_bin += 1
                self.assertLessEqual(got_bin, 4)

                # Ensure no stale frames arrive after tts.stop.
                with self.assertRaises(TimeoutError):
                    await asyncio.wait_for(ws.recv(), 0.25)

                # Same WebSocket remains usable for a second turn (DB-001 barge-in contract).
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920))))
                await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))
                saw_start = False
                saw_bin = 0
                saw_stop = False
                while not saw_stop:
                    m = await asyncio.wait_for(ws.recv(), 4)
                    if isinstance(m, bytes):
                        saw_bin += 1
                    else:
                        d = json.loads(m)
                        if d.get('type') == 'tts' and d.get('state') == 'start':
                            saw_start = True
                        elif d.get('type') == 'tts' and d.get('state') == 'stop':
                            saw_stop = True
                self.assertTrue(saw_start)
                self.assertGreater(saw_bin, 5)
            await self._wait_idle_slot(gw)
        finally:
            await self._stop_gateway(srv)

    async def test_abort_legacy_close_releases_slot(self):
        gw, srv, url = await self._start_gateway(
            Config(TOKEN, port=0, idle_seconds=2, max_seconds=10, abort_closes_session=True)
        )
        try:
            async with self.connect(url=url) as ws:
                session = await self.hello(ws)
                await ws.send(json.dumps({'type': 'abort', 'session_id': session}))
                await asyncio.wait_for(ws.wait_closed(), 2)
            await self._wait_idle_slot(gw)
            async with self.connect(url=url) as ws:
                await self.hello(ws)
        finally:
            await self._stop_gateway(srv)

    async def test_downlink_pacing_long_turn(self):
        gw, srv, url = await self._start_gateway(
            Config(TOKEN, port=0, idle_seconds=5, max_seconds=15, pacing_enabled=True, pacing_burst_frames=3, tts_start_lead_ms=10),
            factory=lambda: MockProvider(tone_ms=900, text='Paced test sentence.'),
        )
        try:
            async with self.connect(url=url) as ws:
                session = await self.hello(ws)
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(1, enc.encode(bytes(1920))))
                await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))
                times = []
                stop_at = None
                while True:
                    m = await asyncio.wait_for(ws.recv(), 4)
                    if isinstance(m, bytes):
                        times.append(time.monotonic())
                    else:
                        d = json.loads(m)
                        if d.get('type') == 'tts' and d.get('state') == 'stop':
                            stop_at = time.monotonic()
                            break
                # 900ms / 60ms = 15 frames; burst=3 -> >=11 paced intervals * 60ms ~= 660ms
                self.assertEqual(len(times), 15)
                span_ms = (times[-1] - times[0]) * 1000
                self.assertGreaterEqual(span_ms, 550)
                self.assertGreaterEqual(stop_at, times[-1])
        finally:
            await self._stop_gateway(srv)

    async def test_auto_mode_without_listen_stop(self):
        gw, srv, url = await self._start_gateway(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, mock_auto_trigger_frames=4, tts_start_lead_ms=10)
        )
        try:
            async with self.connect(url=url) as ws:
                session = await self.hello(ws)
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'auto', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    for _ in range(5):
                        await ws.send(pack_frame(1, enc.encode(bytes(1920))))
                events = []
                bins = 0
                while True:
                    m = await asyncio.wait_for(ws.recv(), 3)
                    if isinstance(m, bytes):
                        bins += 1
                    else:
                        d = json.loads(m)
                        events.append((d['type'], d.get('state')))
                        if events[-1] == ('tts', 'stop'):
                            break
                self.assertEqual(bins, 3)
                self.assertIn(('tts', 'sentence_start'), events)
        finally:
            await self._stop_gateway(srv)

    async def test_slow_upstream_handshake_preroll_nonblocking(self):
        received_frames = []

        class SlowProvider(MockProvider):
            async def start(self):
                await asyncio.sleep(0.25)

            async def audio(self, pcm):
                received_frames.append(pcm[:2])
                await super().audio(pcm)

        gw, srv, url = await self._start_gateway(
            Config(TOKEN, port=0, idle_seconds=4, max_seconds=10, preroll_max_frames=10, tts_start_lead_ms=10),
            factory=SlowProvider,
        )
        try:
            async with self.connect(url=url) as ws:
                session = await self.hello(ws)
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    for idx in range(5):
                        # Encode distinct non-zero 16kHz frames (amplitude differentiates order).
                        amp = (idx + 1) * 500
                        pcm = amp.to_bytes(2, 'little', signed=True) * 960
                        await ws.send(pack_frame(1, enc.encode(pcm)))
                await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))
                while True:
                    m = await asyncio.wait_for(ws.recv(), 4)
                    if isinstance(m, str) and json.loads(m).get('state') == 'stop':
                        break
                self.assertEqual(len(received_frames), 5)
        finally:
            await self._stop_gateway(srv)

    async def test_streaming_subtitle_before_tts_stop(self):
        class StreamingTextProvider(MockProvider):
            async def _emit_mock_turn(self):
                tone = bytes(24000 * 180 // 1000 * 2)
                await self.queue.put(('text', 'Xin chào! '))
                await self.queue.put(('audio', tone[:4320]))
                await self.queue.put(('text', 'Mình là Deskbot Nemo.'))
                await self.queue.put(('audio', tone[4320:]))
                await self.queue.put(('done', None))

        gw, srv, url = await self._start_gateway(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, tts_start_lead_ms=10),
            factory=StreamingTextProvider,
        )
        try:
            async with self.connect(url=url) as ws:
                session = await self.hello(ws)
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(1, enc.encode(bytes(1920))))
                await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))
                order = []
                while True:
                    m = await asyncio.wait_for(ws.recv(), 3)
                    if isinstance(m, bytes):
                        order.append('bin')
                    else:
                        d = json.loads(m)
                        order.append((d.get('type'), d.get('state'), d.get('text')))
                        if d.get('type') == 'tts' and d.get('state') == 'stop':
                            break
                subtitles = [x[2] for x in order if isinstance(x, tuple) and x[1] == 'sentence_start']
                self.assertEqual(subtitles, ['Xin chào!', 'Mình là Deskbot Nemo.'])
                self.assertEqual(order[0][:2], ('tts', 'start'))
                self.assertEqual(order[-1][:2], ('tts', 'stop'))
        finally:
            await self._stop_gateway(srv)

    async def test_capacity(self):
        async with self.connect() as ws:
            await self.hello(ws)
            with self.assertRaises(InvalidStatus) as exc:
                async with self.connect():
                    pass
            self.assertEqual(exc.exception.response.status_code, 503)

    async def test_idle(self):
        async with self.connect() as ws:
            await self.hello(ws)
            await asyncio.wait_for(ws.wait_closed(), 4)
            self.assertEqual(ws.close_code, 1000)

    async def test_invalid_input(self):
        async with self.connect() as ws:
            await self.hello(ws, 2)
            await ws.send(b'x')
            await asyncio.wait_for(ws.wait_closed(), 2)
            self.assertEqual(ws.close_code, 1011)


class GeminiAdapterTest(unittest.IsolatedAsyncioTestCase):
    async def test_wire_shape(self):
        class Fake:
            def __init__(self):
                self.sent = []
                self.closed = False

            async def send(self, x):
                self.sent.append(json.loads(x))

            async def recv(self):
                return '{"setupComplete":{}}'

            async def close(self, **kw):
                self.closed = True

            async def __aiter__(self):
                yield json.dumps({
                    'usageMetadata': {'promptTokenCount': 12, 'responseTokenCount': 34},
                    'serverContent': {
                        'inputTranscription': {'text': 'hi'},
                        'outputTranscription': {'text': 'hello'},
                        'modelTurn': {
                            'parts': [{'inlineData': {'mimeType': 'audio/pcm;rate=24000', 'data': 'AAA='}}]
                        },
                        'turnComplete': True,
                    },
                })
                yield json.dumps({'serverContent': {'interrupted': True}})
                yield json.dumps({'serverContent': {
                    'turnComplete': True,
                    'outputTranscription': {'text': 'stale'},
                    'modelTurn': {'parts': [{'inlineData': {'mimeType': 'audio/pcm;rate=24000', 'data': 'AAE='}}]},
                }})
                yield json.dumps({'serverContent': {
                    'turnComplete': True, 'outputTranscription': {'text': 'new turn'},
                }})

        ws = Fake()
        captured = {}

        async def fake_connect(uri, *a, **kw):
            captured['uri'] = uri
            captured['headers'] = kw.get('additional_headers')
            return ws

        with patch('nemo_gateway.providers.connect', fake_connect):
            p = GeminiProvider(
                'not-a-real-key', voice='Leda', language='vi-VN',
                preset='english_practice', persona='nemo_youthful_v1',
            )
            await p.start()
            self.assertNotIn('key=', captured['uri'])
            self.assertEqual(captured['headers'], {'x-goog-api-key': 'not-a-real-key'})
            await p.audio(b'\0\0')
            await p.end()
            self.assertEqual(ws.sent[0]['setup']['model'], 'models/gemini-live-1')
            self.assertEqual(ws.sent[0]['setup']['generationConfig']['speechConfig'], {
                'languageCode': 'en-US',
                'voiceConfig': {'prebuiltVoiceConfig': {'voiceName': 'Leda'}},
            })
            instruction = ws.sent[0]['setup']['systemInstruction']['parts'][0]['text']
            self.assertIn('English conversation practice partner', instruction)
            self.assertIn('cannot control hardware', instruction)
            self.assertIn('Southern Vietnamese', instruction)
            self.assertEqual(ws.sent[1]['realtimeInput']['audio']['mimeType'], 'audio/pcm;rate=16000')
            self.assertTrue(ws.sent[2]['realtimeInput']['audioStreamEnd'])
            events = [e async for e in p.events()]
            self.assertEqual(
                events,
                [
                    ('usage', {'promptTokenCount': 12, 'responseTokenCount': 34}),
                    ('stt', 'hi'),
                    ('text', 'hello'),
                    ('audio', b'\0\0'),
                    ('done', None),
                    ('interrupted', None),
                    ('text', 'new turn'),
                    ('done', None),
                ],
            )
            await p.cancel_turn()
            self.assertTrue(ws.closed)


class PacingRecoveryTest(unittest.IsolatedAsyncioTestCase):
    async def test_downlink_pacing_recovers_after_upstream_pause(self):
        class PausingProvider:
            def __init__(self):
                self.q = asyncio.Queue()

            async def start(self):
                pass

            def set_listen_mode(self, mode):
                _ = mode

            async def audio(self, pcm):
                _ = pcm

            async def end(self):
                frame = bytes(24000 * 60 // 1000 * 2)
                for _ in range(4):
                    await self.q.put(('audio', frame))
                await asyncio.sleep(0.35)
                for _ in range(6):
                    await self.q.put(('audio', frame))
                await self.q.put(('done', None))

            async def cancel_turn(self):
                pass

            async def events(self):
                while True:
                    yield await self.q.get()

            async def close(self):
                pass

        gw = Gateway(
            Config(
                TOKEN,
                port=0,
                idle_seconds=5,
                max_seconds=15,
                pacing_enabled=True,
                pacing_burst_frames=3,
                tts_start_lead_ms=10,
            ),
            provider_factory=PausingProvider,
        )
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        try:
            with self.assertLogs('nemo', level='INFO') as logs:
                async with connect(
                    url, additional_headers={'Authorization': f'Bearer {TOKEN}'}
                ) as ws:
                    await ws.send(json.dumps({
                        'type': 'hello',
                        'version': 1,
                        'transport': 'websocket',
                        'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                    }))
                    session = json.loads(await ws.recv())['session_id']
                    await ws.send(json.dumps({
                        'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session
                    }))
                    with Codec(16000, True) as enc:
                        await ws.send(pack_frame(1, enc.encode(bytes(1920))))
                    await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))
                    times = []
                    while True:
                        m = await asyncio.wait_for(ws.recv(), 4)
                        if isinstance(m, bytes):
                            times.append(time.monotonic())
                        else:
                            d = json.loads(m)
                            if d.get('type') == 'tts' and d.get('state') == 'stop':
                                break
                    self.assertEqual(len(times), 10)
                    # Post-pause 6 frames with burst=3 must pace the tail instead of dumping all 6 at once.
                    post_pause_span_ms = (times[9] - times[4]) * 1000
                    self.assertGreaterEqual(post_pause_span_ms, 130)
                deadline = time.monotonic() + 2
                while gw.active and time.monotonic() < deadline:
                    await asyncio.sleep(0.01)
            joined = '\n'.join(logs.output)
            self.assertIn("'downlink_underruns': 1", joined)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_provider_interrupted_emits_interrupted_stop_and_continues(self):
        class InterruptingProvider:
            def __init__(self):
                self.q = asyncio.Queue()
                self.audio_chunks = 0
                self.turn2_sent = False

            async def start(self):
                pass

            def set_listen_mode(self, mode):
                _ = mode

            async def audio(self, pcm):
                _ = pcm
                self.audio_chunks += 1
                if self.audio_chunks == 1:
                    frame = bytes(24000 * 60 // 1000 * 2)
                    for _ in range(12):
                        await self.q.put(('audio', frame))
                    await asyncio.sleep(0.05)
                    await self.q.put(('interrupted', None))
                elif not self.turn2_sent and self.audio_chunks >= 2:
                    self.turn2_sent = True
                    frame = bytes(24000 * 60 // 1000 * 2)
                    await self.q.put(('audio', frame))
                    await self.q.put(('audio', frame))
                    await self.q.put(('done', None))

            async def end(self):
                pass

            async def cancel_turn(self):
                pass

            async def events(self):
                while True:
                    yield await self.q.get()

            async def close(self):
                pass

        gw = Gateway(
            Config(
                TOKEN,
                port=0,
                idle_seconds=5,
                max_seconds=15,
                pacing_enabled=True,
                pacing_burst_frames=2,
                tts_start_lead_ms=10,
            ),
            provider_factory=InterruptingProvider,
        )
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        try:
            with self.assertLogs('nemo', level='INFO') as logs:
                async with connect(
                    url, additional_headers={'Authorization': f'Bearer {TOKEN}'}
                ) as ws:
                    await ws.send(json.dumps({
                        'type': 'hello',
                        'version': 2,
                        'transport': 'websocket',
                        'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                    }))
                    session = json.loads(await ws.recv())['session_id']
                    await ws.send(json.dumps({
                        'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                    }))
                    with Codec(16000, True) as enc:
                        await ws.send(pack_frame(2, enc.encode(bytes(1920))))
                        got_interrupted = False
                        while not got_interrupted:
                            m = await asyncio.wait_for(ws.recv(), 4)
                            if isinstance(m, str):
                                d = json.loads(m)
                                if d.get('type') == 'tts' and d.get('state') == 'stop' and d.get('interrupted') is True:
                                    got_interrupted = True
                        self.assertTrue(got_interrupted)
                        # Send turn 2 on the same open WebSocket session.
                        await ws.send(pack_frame(2, enc.encode(bytes(1920))))
                        turn2_frames = 0
                        while True:
                            m = await asyncio.wait_for(ws.recv(), 4)
                            if isinstance(m, bytes):
                                turn2_frames += 1
                            else:
                                d = json.loads(m)
                                if d.get('type') == 'tts' and d.get('state') == 'stop':
                                    self.assertIsNone(d.get('interrupted'))
                                    break
                        self.assertEqual(turn2_frames, 2)
                deadline = time.monotonic() + 2
                while gw.active and time.monotonic() < deadline:
                    await asyncio.sleep(0.01)
            self.assertIn("'barge_in_count': 1", '\n'.join(logs.output))
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_idle_timeout_fires_during_silent_audio_stream(self):
        class SilentProvider:
            def __init__(self):
                self.q = asyncio.Queue()

            async def start(self):
                pass

            def set_listen_mode(self, mode):
                _ = mode

            async def audio(self, pcm):
                _ = pcm

            async def end(self):
                pass

            async def cancel_turn(self):
                pass

            async def events(self):
                while True:
                    yield await self.q.get()

            async def close(self):
                pass

        gw = Gateway(
            Config(TOKEN, port=0, idle_seconds=1, max_seconds=10),
            provider_factory=SilentProvider,
        )
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        try:
            async with connect(
                url, additional_headers={'Authorization': f'Bearer {TOKEN}'}
            ) as ws:
                await ws.send(json.dumps({
                    'type': 'hello',
                    'version': 2,
                    'transport': 'websocket',
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await ws.recv())['session_id']
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    silence = pack_frame(2, enc.encode(bytes(1920)))
                    deadline = time.monotonic() + 3.0
                    closed = False
                    while time.monotonic() < deadline:
                        try:
                            await ws.send(silence)
                        except ConnectionClosed:
                            closed = True
                            break
                        await asyncio.sleep(0.06)
                self.assertTrue(closed)
                await asyncio.wait_for(ws.wait_closed(), 2)
                self.assertEqual(ws.close_code, 1000)
        finally:
            srv.close()
            await srv.wait_closed()


class ProductControlPlaneTest(unittest.IsolatedAsyncioTestCase):
    async def test_multi_session_capacity_limit(self):
        gw = Gateway(Config(TOKEN, port=0, idle_seconds=5, max_seconds=10, max_concurrent_sessions=2))
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        headers = {'Authorization': f'Bearer {TOKEN}'}
        try:
            async with connect(url, additional_headers=headers) as ws1:
                async with connect(url, additional_headers=headers) as ws2:
                    self.assertEqual(len(gw._active_sessions), 2)
                    with self.assertRaises(InvalidStatus) as exc:
                        async with connect(url, additional_headers=headers):
                            pass
                    self.assertEqual(exc.exception.response.status_code, 503)
                    await ws1.ping()
                    await ws2.ping()
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_control_plane_authorize_usage_dedup_and_quota_deny(self):
        calls = []
        cfg = Config(
            token='',
            port=0,
            idle_seconds=20,
            max_seconds=300,
            max_concurrent_sessions=5,
            control_url='https://control.invalid',
            control_secret='test-shared-control-secret-32chars!',
        )
        tok_ok = derive_device_token(cfg.control_secret, 'deskbot-01', 1)
        tok_deny = derive_device_token(cfg.control_secret, 'deskbot-02', 1)

        async def fake_control(path, payload, timeout):
            calls.append((path, payload))
            if path.endswith('/authorize'):
                if payload['token'] == tok_deny:
                    return 429, {'ok': False, 'allowed': False, 'reason': 'device_quota_exceeded'}
                return 200, {
                    'ok': True,
                    'allowed': True,
                    'device_id': 'deskbot-01',
                    'config': {
                        'model': 'gemini-live-1',
                        'language': 'en-US',
                        'voice': 'Aoede',
                        'preset': 'english_practice',
                        'idle_seconds': 20,
                        'max_seconds': 120,
                    },
                    'remaining_device_sec': 600,
                    'remaining_fleet_sec': 1200,
                }
            return 200, {'ok': True, 'recorded': True}

        class UsageProvider:
            def __init__(self):
                self.q = asyncio.Queue()

            async def start(self):
                pass

            def set_listen_mode(self, mode):
                _ = mode

            async def audio(self, pcm):
                _ = pcm

            async def end(self):
                frame = bytes(24000 * 60 // 1000 * 2)
                # Cumulative usage reports on same provider instance must use max, not sum.
                await self.q.put(('usage', {'promptTokenCount': 100, 'responseTokenCount': 40}))
                await self.q.put(('audio', frame))
                await self.q.put(('usage', {'promptTokenCount': 250, 'responseTokenCount': 90}))
                await self.q.put(('done', None))

            async def cancel_turn(self):
                pass

            async def events(self):
                while True:
                    yield await self.q.get()

            async def close(self):
                pass

        gw = Gateway(cfg, provider_factory=UsageProvider, control_client=fake_control)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        try:
            # Denied quota closes with 1013 and never posts usage.
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok_deny}', 'X-Nemo-Device-Id': 'deskbot-02'},
            ) as ws_denied:
                await asyncio.wait_for(ws_denied.wait_closed(), 2)
                self.assertEqual(ws_denied.close_code, 1013)

            # Allowed session runs turn and reports max cumulative tokens once.
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok_ok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws:
                await ws.send(json.dumps({
                    'type': 'hello',
                    'version': 2,
                    'transport': 'websocket',
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await ws.recv())['session_id']
                await ws.send(json.dumps({'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session}))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920))))
                await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))
                while True:
                    m = await asyncio.wait_for(ws.recv(), 4)
                    if isinstance(m, str) and json.loads(m).get('state') == 'stop':
                        break
            deadline = time.monotonic() + 2
            while gw.active and time.monotonic() < deadline:
                await asyncio.sleep(0.01)

            usage_calls = [p for path, p in calls if path.endswith('/usage')]
            self.assertEqual(len(usage_calls), 1)
            self.assertEqual(usage_calls[0]['device_id'], 'deskbot-01')
            self.assertEqual(usage_calls[0]['input_tokens'], 250)
            self.assertEqual(usage_calls[0]['output_tokens'], 90)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_control_plane_forged_token_rejected_locally_without_http(self):
        calls = []

        async def fake_control(path, payload, timeout):
            calls.append((path, payload))
            return 200, {'ok': True, 'allowed': True}

        cfg = Config(
            token='',
            port=0,
            control_url='https://control.invalid',
            control_secret='test-shared-control-secret-32chars!',
        )
        gw = Gateway(cfg, control_client=fake_control)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        forged = 'nv1.deskbot-01.1.' + ('f' * 32)
        try:
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {forged}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws:
                await asyncio.wait_for(ws.wait_closed(), 2)
                self.assertEqual(ws.close_code, 1008)
            self.assertEqual(calls, [])
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_control_plane_warm_cache_fast_hello_and_bg_kill_switch(self):
        auth_count = 0
        reval_gate = asyncio.Event()

        async def fake_control(path, payload, timeout):
            nonlocal auth_count
            if path.endswith('/authorize'):
                auth_count += 1
                if auth_count == 1:
                    return 200, {
                        'ok': True,
                        'allowed': True,
                        'device_id': 'deskbot-01',
                        'config': {'model': 'gemini-live-1', 'language': 'vi-VN', 'preset': 'vi_general'},
                        'remaining_device_sec': 600,
                        'remaining_fleet_sec': 1200,
                    }
                await reval_gate.wait()
                return 503, {'ok': False, 'allowed': False, 'reason': 'gateway_disabled'}
            return 200, {'ok': True, 'recorded': True}

        cfg = Config(
            token='',
            port=0,
            max_concurrent_sessions=5,
            control_url='https://control.invalid',
            control_secret='test-shared-control-secret-32chars!',
            auth_cache_ttl_s=60,
        )
        gw = Gateway(cfg, control_client=fake_control)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        tok = derive_device_token(cfg.control_secret, 'deskbot-01', 1)
        hello_req = json.dumps({
            'type': 'hello',
            'version': 2,
            'transport': 'websocket',
            'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
        })
        try:
            # Session 1 warms cache.
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws1:
                await ws1.send(hello_req)
                self.assertEqual(json.loads(await asyncio.wait_for(ws1.recv(), 2))['type'], 'hello')

            # Session 2 must receive hello immediately while background revalidation is blocked.
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws2:
                await ws2.send(hello_req)
                resp2 = json.loads(await asyncio.wait_for(ws2.recv(), 1))
                self.assertEqual(resp2['type'], 'hello')
                # Release kill switch -> active session must close with 1013 and evict cache.
                reval_gate.set()
                await asyncio.wait_for(ws2.wait_closed(), 2)
                self.assertEqual(ws2.close_code, 1013)
            self.assertNotIn('deskbot-01', gw._auth_cache)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_control_plane_fresh_snapshot_before_next_hello(self):
        second_auth = asyncio.Event()
        release_auth = asyncio.Event()
        auth_count = 0

        async def fake_control(path, payload, timeout):
            nonlocal auth_count
            if not path.endswith('/authorize'):
                return 200, {'ok': True}
            auth_count += 1
            if auth_count > 1:
                second_auth.set()
                await release_auth.wait()
            return 200, {
                'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                'require_fresh_snapshot': True,
                'config': {'voice': 'Puck' if auth_count == 1 else 'Leda'},
            }

        secret = 'test-shared-control-secret-32chars!'
        cfg = Config(token='', port=0, max_concurrent_sessions=2, control_url='https://control.invalid', control_secret=secret)
        gw = Gateway(cfg, control_client=fake_control)
        received_voices = []
        create_provider = gw._create_provider

        def record_provider(overrides):
            received_voices.append(overrides['voice'])
            return create_provider(overrides)

        gw._create_provider = record_provider
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        token = derive_device_token(secret, 'deskbot-01', 1)
        headers = {'Authorization': f'Bearer {token}', 'X-Nemo-Device-Id': 'deskbot-01'}
        hello = json.dumps({
            'type': 'hello', 'version': 2, 'transport': 'websocket',
            'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
        })
        try:
            async with connect(f'ws://127.0.0.1:{port}/voice', additional_headers=headers) as ws:
                await ws.send(hello)
                self.assertEqual(json.loads(await asyncio.wait_for(ws.recv(), 2))['type'], 'hello')
            async with connect(f'ws://127.0.0.1:{port}/voice', additional_headers=headers) as ws:
                await ws.send(hello)
                await asyncio.wait_for(second_auth.wait(), 2)
                with self.assertRaises(TimeoutError):
                    await asyncio.wait_for(ws.recv(), 0.05)
                release_auth.set()
                self.assertEqual(json.loads(await asyncio.wait_for(ws.recv(), 2))['type'], 'hello')
            self.assertEqual(received_voices, ['Puck', 'Leda'])
        finally:
            release_auth.set()
            srv.close()
            await srv.wait_closed()

    async def test_control_plane_cached_quota_deduction(self):
        auth_calls = 0

        async def fake_control(path, payload, timeout):
            nonlocal auth_calls
            if path.endswith('/authorize'):
                auth_calls += 1
                if auth_calls == 1:
                    return 200, {
                        'ok': True,
                        'allowed': True,
                        'device_id': 'deskbot-01',
                        'config': {'model': 'gemini-live-1', 'language': 'vi-VN', 'preset': 'vi_general'},
                        'remaining_device_sec': 1,
                        'remaining_fleet_sec': 600,
                    }
                return 429, {'ok': False, 'allowed': False, 'reason': 'device_quota_exceeded'}
            return 200, {'ok': True, 'recorded': True}

        cfg = Config(
            token='',
            port=0,
            control_url='https://control.invalid',
            control_secret='test-shared-control-secret-32chars!',
            auth_cache_ttl_s=60,
        )
        gw = Gateway(cfg, control_client=fake_control)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        tok = derive_device_token(cfg.control_secret, 'deskbot-01', 1)
        try:
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws1:
                await ws1.send(json.dumps({
                    'type': 'hello',
                    'version': 2,
                    'transport': 'websocket',
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                await asyncio.wait_for(ws1.recv(), 2)
                await asyncio.sleep(0.6)
            deadline = time.monotonic() + 2
            while gw.active and time.monotonic() < deadline:
                await asyncio.sleep(0.01)
            # After rounding >= 1s deducted, cached quota is 0 so next session must re-check Worker and get 1013.
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws2:
                await asyncio.wait_for(ws2.wait_closed(), 2)
                self.assertEqual(ws2.close_code, 1013)
            self.assertEqual(auth_calls, 2)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_provider_billing_error_classified_and_reported(self):
        usage_reports = []

        async def fake_control(path, payload, timeout):
            if path.endswith('/authorize'):
                return 200, {
                    'ok': True,
                    'allowed': True,
                    'device_id': 'deskbot-01',
                    'config': {'model': 'gemini-live-1', 'language': 'vi-VN', 'preset': 'vi_general'},
                    'remaining_device_sec': 600,
                    'remaining_fleet_sec': 1200,
                }
            usage_reports.append(payload)
            return 200, {'ok': True, 'recorded': True}

        class DepletedProvider:
            async def start(self):
                raise ProviderError('provider_billing_depleted')

            def set_listen_mode(self, mode):
                _ = mode

            async def audio(self, pcm):
                _ = pcm

            async def end(self):
                pass

            async def events(self):
                if False:
                    yield None, None

            async def close(self):
                pass

        cfg = Config(
            token='',
            port=0,
            control_url='https://control.invalid',
            control_secret='test-shared-control-secret-32chars!',
        )
        gw = Gateway(cfg, provider_factory=DepletedProvider, control_client=fake_control)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        tok = derive_device_token(cfg.control_secret, 'deskbot-01', 1)
        try:
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws:
                await ws.send(json.dumps({
                    'type': 'hello',
                    'version': 2,
                    'transport': 'websocket',
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session}))
                await asyncio.wait_for(ws.wait_closed(), 3)
                self.assertEqual(ws.close_code, 1011)
                self.assertEqual(ws.close_reason, 'provider_billing_depleted')
            deadline = time.monotonic() + 2
            while gw.active and time.monotonic() < deadline:
                await asyncio.sleep(0.01)
            self.assertEqual(len(usage_reports), 1)
            self.assertEqual(usage_reports[0]['close_reason'], 'provider_billing_depleted')
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_control_plane_syncs_user_and_assistant_transcripts(self):
        transcripts = []

        async def fake_control(path, payload, timeout):
            if path.endswith('/authorize'):
                return 200, {
                    'ok': True,
                    'allowed': True,
                    'device_id': 'deskbot-01',
                    'config': {'model': 'gemini-live-1', 'language': 'vi-VN', 'preset': 'vi_general'},
                    'remaining_device_sec': 600,
                    'remaining_fleet_sec': 1200,
                }
            if path.endswith('/transcript'):
                transcripts.append(payload)
                return 200, {'ok': True, 'recorded': True}
            return 200, {'ok': True, 'recorded': True}

        class TranscriptProvider:
            def __init__(self):
                self.q = asyncio.Queue()

            async def start(self):
                pass

            def set_listen_mode(self, mode):
                _ = mode

            async def audio(self, pcm):
                _ = pcm

            async def end(self):
                frame = bytes(24000 * 60 // 1000 * 2)
                await self.q.put(('stt', 'Chào '))
                await self.q.put(('stt', 'Nemo'))
                await self.q.put(('text', 'Xin chào bạn! '))
                await self.q.put(('audio', frame))
                await self.q.put(('interrupted', None))
                await self.q.put(('stt', 'Kể chuyện'))
                await self.q.put(('text', 'Ngày xửa ngày xưa.'))
                await self.q.put(('done', None))

            async def cancel_turn(self):
                pass

            async def events(self):
                while True:
                    yield await self.q.get()

            async def close(self):
                pass

        cfg = Config(
            token='',
            port=0,
            control_url='https://control.invalid',
            control_secret='test-shared-control-secret-32chars!',
        )
        gw = Gateway(cfg, provider_factory=TranscriptProvider, control_client=fake_control)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        tok = derive_device_token(cfg.control_secret, 'deskbot-01', 1)
        try:
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws:
                await ws.send(json.dumps({
                    'type': 'hello',
                    'version': 2,
                    'transport': 'websocket',
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({'type': 'listen', 'state': 'start', 'mode': 'manual', 'session_id': session}))
                await ws.send(json.dumps({'type': 'listen', 'state': 'stop', 'session_id': session}))
                await asyncio.sleep(0.3)
            deadline = time.monotonic() + 2
            while gw.active and time.monotonic() < deadline:
                await asyncio.sleep(0.01)

            finals = [t for t in transcripts if t.get('final') is not False]
            partials = [t for t in transcripts if t.get('final') is False]
            self.assertGreaterEqual(len(partials), 2)
            self.assertEqual(len(finals), 4)
            self.assertEqual(finals[0]['role'], 'user')
            self.assertEqual(finals[0]['text'], 'Chào Nemo')
            self.assertEqual(finals[0]['interrupted'], False)
            self.assertEqual(finals[1]['role'], 'assistant')
            self.assertEqual(finals[1]['text'], 'Xin chào bạn!')
            self.assertEqual(finals[1]['interrupted'], True)
            self.assertEqual(finals[2]['role'], 'user')
            self.assertEqual(finals[2]['text'], 'Kể chuyện')
            self.assertEqual(finals[3]['role'], 'assistant')
            self.assertEqual(finals[3]['text'], 'Ngày xửa ngày xưa.')
            self.assertEqual(finals[3]['interrupted'], False)
            final_ids = {t['id'] for t in finals}
            self.assertEqual(len(final_ids), 4)
            # Every partial snapshot must share the exact same id and created_at as its final turn.
            final_by_id = {t['id']: t for t in finals}
            for p in partials:
                self.assertIn(p['id'], final_by_id)
                self.assertEqual(p['created_at'], final_by_id[p['id']]['created_at'])
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_preview_voice_auth_wav_and_cache(self):
        import urllib.request
        import urllib.error
        import os
        import tempfile
        from nemo_gateway.providers import wrap_pcm16_wav

        secret = 'test-preview-secret-padding-123456'
        cache_dir = os.path.join(tempfile.gettempdir(), 'nemo_voice_preview_cache')
        import hashlib
        cache_key = hashlib.sha256(
            json.dumps(['gemini-live-1', 'Kore', 'en-US', '', 'live-preview-v2']).encode()
        ).hexdigest()
        cache_file = os.path.join(cache_dir, f'{cache_key}.wav')
        if os.path.exists(cache_file):
            os.remove(cache_file)

        calls = []

        async def fake_synth(voice, language):
            calls.append((voice, language))
            return wrap_pcm16_wav(b'\x00\x00' * 240, 24000, 1)

        cfg = Config(token='dummy-token', port=0, provider='mock', control_url='https://example.invalid', control_secret=secret)
        gw = Gateway(cfg, preview_synth=fake_synth)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'http://127.0.0.1:{port}/internal/preview-voice?voice=Kore&language=en-US'
        try:
            def fetch(headers):
                req = urllib.request.Request(url, headers=headers)
                with urllib.request.urlopen(req, timeout=3) as resp:
                    return resp.status, resp.headers.get('Content-Type'), resp.read()

            with self.assertRaises(urllib.error.HTTPError) as ctx:
                await asyncio.to_thread(fetch, {})
            self.assertEqual(ctx.exception.code, 401)

            st1, ct1, data1 = await asyncio.to_thread(fetch, {'X-Voice-Gateway-Secret': secret})
            self.assertEqual(st1, 200)
            self.assertEqual(ct1, 'audio/wav')
            self.assertTrue(data1.startswith(b'RIFF'))
            self.assertEqual(len(calls), 1)

            st2, _, data2 = await asyncio.to_thread(fetch, {'X-Voice-Gateway-Secret': secret})
            self.assertEqual(st2, 200)
            self.assertEqual(data2, data1)
            self.assertEqual(len(calls), 1)
        finally:
            if os.path.exists(cache_file):
                os.remove(cache_file)
            srv.close()
            await srv.wait_closed()

    def test_default_factory_forwards_custom_prompt(self):
        cfg = Config(token='dummy-token', provider='gemini', key='dummy-key', control_secret='s' * 32)
        gw = Gateway(cfg)
        prov = gw._default_factory(
            model='gemini-live-1',
            language='vi-VN',
            voice='Puck',
            preset='vi_general',
            custom_prompt='Hãy nói chuyện hài hước và thân thiện.',
        )
        self.assertEqual(prov.voice, 'Puck')
        self.assertEqual(prov.custom_prompt, 'Hãy nói chuyện hài hước và thân thiện.')

    async def test_cold_auth_overlaps_hello_and_denies_without_hello(self):
        auth_started = asyncio.Event()
        allow_auth = asyncio.Event()
        auth_mode = 'allow'

        async def fake_control(path, payload, timeout):
            if path.endswith('/authorize'):
                auth_started.set()
                await allow_auth.wait()
                if auth_mode == 'deny':
                    return 429, {'ok': False, 'allowed': False, 'reason': 'quota_exceeded'}
                return 200, {
                    'ok': True,
                    'allowed': True,
                    'device_id': 'deskbot-01',
                    'config': {'model': 'gemini-live-1', 'language': 'vi-VN', 'preset': 'vi_general'},
                    'remaining_device_sec': 600,
                    'remaining_fleet_sec': 1200,
                }
            return 200, {'ok': True, 'recorded': True}

        cfg = Config(
            token='',
            port=0,
            control_url='https://control.invalid',
            control_secret='test-shared-control-secret-32chars!',
            auth_cache_ttl_s=0,
        )
        gw = Gateway(cfg, control_client=fake_control)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        tok = derive_device_token(cfg.control_secret, 'deskbot-01', 1)
        try:
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws:
                await asyncio.wait_for(auth_started.wait(), 2)
                # Send hello while cold /authorize is still in flight; gateway must consume it.
                await ws.send(json.dumps({
                    'type': 'hello',
                    'version': 2,
                    'transport': 'websocket',
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                allow_auth.set()
                resp = json.loads(await asyncio.wait_for(ws.recv(), 2))
                self.assertEqual(resp['type'], 'hello')

            # Denied cold /authorize must close immediately even when client never sends hello.
            auth_mode = 'deny'
            auth_started.clear()
            allow_auth.set()
            async with connect(
                url,
                additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'},
            ) as ws2:
                await asyncio.wait_for(ws2.wait_closed(), 2)
                self.assertEqual(ws2.close_code, 1013)
        finally:
            srv.close()
            await srv.wait_closed()

    def test_control_conn_rotates_after_idle(self):
        cfg = Config(
            token='',
            control_url='https://control.invalid',
            control_secret='test-shared-control-secret-32chars!',
        )
        gw = Gateway(cfg)

        class FakeConn:
            def __init__(self):
                self.closed = False
                self.timeout = 4.0
                self.sock = None

            def close(self):
                self.closed = True

        stale = FakeConn()
        gw._control_conn = stale
        gw._control_conn_last_used = time.monotonic() - 25.0
        with gw._control_lock:
            fresh = gw._ensure_control_conn_locked(4.0)
        self.assertTrue(stale.closed)
        self.assertIsNot(fresh, stale)
        gw._close_control_conn_locked()

    async def test_eager_provider_prewarm_starts_on_hello_and_updates_mode(self):
        started_event = asyncio.Event()
        seen_modes = []
        finish_start = asyncio.Event()

        class PrewarmProvider(MockProvider):
            async def start(self):
                started_event.set()
                await finish_start.wait()

            def set_listen_mode(self, mode):
                seen_modes.append(mode)
                super().set_listen_mode(mode)

        gw = Gateway(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, tts_start_lead_ms=10),
            provider_factory=PrewarmProvider,
        )
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello',
                    'transport': 'websocket',
                    'version': 2,
                    'audio_params': {
                        'format': 'opus',
                        'sample_rate': 16000,
                        'channels': 1,
                        'frame_duration': 60,
                    },
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                # Provider must start right after hello, BEFORE listen.start is sent.
                await asyncio.wait_for(started_event.wait(), 1.5)
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                await asyncio.sleep(0.05)
                finish_start.set()
                await asyncio.sleep(0.05)
                self.assertIn('realtime', seen_modes)
        finally:
            finish_start.set()
            srv.close()
            await srv.wait_closed()

    async def test_mid_speech_provider_stall_recovers_to_listening_without_repeating(self):
        posted_transcripts = []

        class StallingProvider(MockProvider):
            async def audio(self, pcm):
                if not self._auto_triggered:
                    self._auto_triggered = True
                    sample_count = 24000 * 180 // 1000
                    tone = bytes(sample_count * 2)
                    await self.queue.put(('text', 'Đang trả lời giữa câu'))
                    await self.queue.put(('audio', tone))
                    # Deliberately omit ('done', None) to simulate Gemini Live stall.

        gw = Gateway(
            Config(
                TOKEN,
                port=0,
                idle_seconds=5,
                max_seconds=12,
                speaking_stall_seconds=1.0,
                tts_start_lead_ms=10,
                control_url='http://127.0.0.1:9',
                control_secret='x' * 32,
            ),
            provider_factory=StallingProvider,
        )
        tok = derive_device_token(gw.cfg.control_secret, 'deskbot-01', 1)

        async def fake_control_post(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                return 200, {'ok': True, 'allowed': True, 'device_id': 'deskbot-01', 'config': {}}
            if path == '/api/internal/voice-gateway/transcript':
                posted_transcripts.append(payload)
                return 200, {'ok': True}
            return 200, {'ok': True}

        gw._control_post = fake_control_post
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    opus_pkt = enc.encode(bytes(1920))
                await ws.send(pack_frame(2, opus_pkt, 0))
                saw_start = False
                saw_stop_interrupted = False
                audio_pkts = 0
                deadline = time.monotonic() + 4.0
                while time.monotonic() < deadline and not saw_stop_interrupted:
                    msg = await asyncio.wait_for(ws.recv(), 2.5)
                    if isinstance(msg, bytes):
                        audio_pkts += 1
                    else:
                        data = json.loads(msg)
                        if data.get('type') == 'tts' and data.get('state') == 'start':
                            saw_start = True
                        if data.get('type') == 'tts' and data.get('state') == 'stop' and data.get('interrupted') is True:
                            saw_stop_interrupted = True
                self.assertTrue(saw_start)
                self.assertTrue(saw_stop_interrupted)
                # Ensure no repeated audio arrives after recovery.
                count_at_stop = audio_pkts
                await asyncio.sleep(0.3)
                self.assertEqual(audio_pkts, count_at_stop)
            await asyncio.sleep(0.15)
            finals = [t for t in posted_transcripts if t.get('role') == 'assistant' and t.get('final') is True]
            self.assertTrue(finals, f'Expected final interrupted transcript, got {posted_transcripts}')
            self.assertTrue(finals[-1]['interrupted'])
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_mid_speech_provider_disconnect_flushes_interrupted_terminal_events(self):
        posted_transcripts = []

        class CrashingProvider(MockProvider):
            async def audio(self, pcm):
                if not self._auto_triggered:
                    self._auto_triggered = True
                    await self.queue.put(('text', 'Câu bị ngắt kết nối'))
                    await self.queue.put(('audio', bytes(24000 * 180 // 1000 * 2)))
                    await asyncio.sleep(0.25)
                    raise ProviderError('provider_closed_1006')

            async def events(self):
                while True:
                    ev = await self.queue.get()
                    yield ev

        gw = Gateway(
            Config(
                TOKEN,
                port=0,
                idle_seconds=5,
                max_seconds=10,
                speaking_stall_seconds=5.0,
                tts_start_lead_ms=10,
                control_url='http://127.0.0.1:9',
                control_secret='x' * 32,
            ),
            provider_factory=CrashingProvider,
        )
        tok = derive_device_token(gw.cfg.control_secret, 'deskbot-01', 1)

        async def fake_control_post(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                return 200, {'ok': True, 'allowed': True, 'device_id': 'deskbot-01', 'config': {}}
            if path == '/api/internal/voice-gateway/transcript':
                posted_transcripts.append(payload)
                return 200, {'ok': True}
            return 200, {'ok': True}

        gw._control_post = fake_control_post
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    opus_pkt = enc.encode(bytes(1920))
                await ws.send(pack_frame(2, opus_pkt, 0))
                saw_interrupted_stop = False
                try:
                    for _ in range(30):
                        msg = await asyncio.wait_for(ws.recv(), 2.0)
                        if isinstance(msg, str):
                            data = json.loads(msg)
                            if data.get('type') == 'tts' and data.get('state') == 'stop' and data.get('interrupted') is True:
                                saw_interrupted_stop = True
                except Exception:
                    pass
                self.assertTrue(saw_interrupted_stop)
            await asyncio.sleep(0.15)
            finals = [t for t in posted_transcripts if t.get('role') == 'assistant' and t.get('final') is True]
            self.assertTrue(finals)
            self.assertTrue(finals[-1]['interrupted'])
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_half_open_client_send_timeout_closes_cleanly(self):
        cfg = Config(TOKEN, port=0, idle_seconds=5, max_seconds=10, ws_send_timeout_s=0.5)
        self.assertEqual(cfg.ws_send_timeout_s, 0.5)
        closed = False

        class SlowWs:
            def __init__(self):
                self.request = type('R', (), {'path': '/voice', 'headers': {'Authorization': f'Bearer {TOKEN}'}})()
                self.remote_address = ('127.0.0.1', 12345)
                self._sent_hello = False

            async def send(self, _data):
                await asyncio.sleep(5.0)

            async def close(self, *_args):
                nonlocal closed
                closed = True

            async def recv(self):
                if not self._sent_hello:
                    self._sent_hello = True
                    return json.dumps({
                        'type': 'hello', 'transport': 'websocket', 'version': 2,
                        'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                    })
                await asyncio.sleep(5.0)

        gw = Gateway(cfg)
        t0 = time.monotonic()
        await asyncio.wait_for(gw.handler(SlowWs()), timeout=2.5)
        self.assertTrue(closed)
        self.assertLess(time.monotonic() - t0, 2.0)

    async def test_final_transcript_retry_completes_before_teardown_without_duplicates(self):
        attempts = []

        class QuickTurnProvider(MockProvider):
            async def audio(self, pcm):
                if not self._auto_triggered:
                    self._auto_triggered = True
                    await self.queue.put(('text', 'Câu cuối cần retry đủ 3 lần'))
                    await self.queue.put(('audio', bytes(24000 * 120 // 1000 * 2)))
                    await self.queue.put(('done', None))

            async def events(self):
                while True:
                    ev = await self.queue.get()
                    yield ev

        cfg = Config(
            TOKEN,
            port=0,
            idle_seconds=5,
            max_seconds=15,
            tts_start_lead_ms=10,
            final_transcript_attempts=3,
            final_transcript_timeout_s=1.5,
            final_transcript_backoff_s=0.25,
            control_url='http://127.0.0.1:9',
            control_secret='x' * 32,
        )
        # Verify teardown drain deadline strictly exceeds worst-case retry budget (3*1.5 + 2*0.25 = 5.0s).
        self.assertGreater(cfg.final_transcript_drain_timeout_s, 5.0)
        gw = Gateway(cfg, provider_factory=QuickTurnProvider)
        tok = derive_device_token(gw.cfg.control_secret, 'deskbot-01', 1)

        async def fake_control_post(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                return 200, {'ok': True, 'allowed': True, 'device_id': 'deskbot-01', 'config': {}}
            if path == '/api/internal/voice-gateway/transcript':
                if payload.get('role') == 'assistant' and payload.get('final') is True:
                    attempts.append((payload.get('id'), timeout))
                    if len(attempts) < 3:
                        await asyncio.sleep(0.05)
                        raise RuntimeError('transient_d1_error')
                return 200, {'ok': True}
            return 200, {'ok': True}

        gw._control_post = fake_control_post
        srv = await gw.serve()
        url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920)), 0))
                deadline = time.monotonic() + 3.0
                while time.monotonic() < deadline:
                    msg = await asyncio.wait_for(ws.recv(), 2.0)
                    if isinstance(msg, str) and json.loads(msg).get('state') == 'stop':
                        break
            deadline = time.monotonic() + 2.0
            while gw.active and time.monotonic() < deadline:
                await asyncio.sleep(0.01)
            self.assertFalse(gw.active)
            self.assertEqual(len(attempts), 3)
            ids = {item[0] for item in attempts}
            self.assertEqual(len(ids), 1)
            self.assertTrue(all(t == 1.5 for _, t in attempts))
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_concurrent_abort_provider_error_and_finally_emit_single_tts_stop(self):
        class RacingCrashProvider(MockProvider):
            async def audio(self, pcm):
                if not self._auto_triggered:
                    self._auto_triggered = True
                    await self.queue.put(('text', 'Kiểm tra stop idempotent'))
                    await self.queue.put(('audio', bytes(24000 * 180 // 1000 * 2)))
                    await asyncio.sleep(0.15)
                    raise ProviderError('provider_reset')

            async def events(self):
                while True:
                    ev = await self.queue.get()
                    yield ev

        gw = Gateway(
            Config(TOKEN, port=0, idle_seconds=5, max_seconds=10, tts_start_lead_ms=10),
            provider_factory=RacingCrashProvider,
        )
        srv = await gw.serve()
        url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920)), 0))
                stops = []
                sent_abort = False
                deadline = time.monotonic() + 3.0
                while time.monotonic() < deadline:
                    try:
                        msg = await asyncio.wait_for(ws.recv(), 1.0)
                    except (ConnectionClosed, TimeoutError):
                        break
                    if isinstance(msg, str):
                        data = json.loads(msg)
                        if data.get('type') == 'tts' and data.get('state') == 'start' and not sent_abort:
                            sent_abort = True
                            await ws.send(json.dumps({'type': 'abort', 'session_id': session}))
                        elif data.get('type') == 'tts' and data.get('state') == 'stop':
                            stops.append(data)
                self.assertEqual(len(stops), 1, f'Expected exactly 1 tts stop, got {stops}')
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_delayed_audio_within_stall_threshold_does_not_false_trigger(self):
        class DelayedAudioProvider(MockProvider):
            async def audio(self, pcm):
                if not self._auto_triggered:
                    self._auto_triggered = True
                    await self.queue.put(('text', 'Chậm nhưng hợp lệ.'))
                    await self.queue.put(('audio', bytes(24000 * 120 // 1000 * 2)))
                    await asyncio.sleep(0.55)
                    await self.queue.put(('audio', bytes(24000 * 120 // 1000 * 2)))
                    await self.queue.put(('done', None))

            async def events(self):
                while True:
                    ev = await self.queue.get()
                    yield ev

        gw = Gateway(
            Config(TOKEN, port=0, idle_seconds=5, max_seconds=10, speaking_stall_seconds=1.5, tts_start_lead_ms=10),
            provider_factory=DelayedAudioProvider,
        )
        srv = await gw.serve()
        url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920)), 0))
                audio_pkts = 0
                stops = []
                deadline = time.monotonic() + 3.0
                while time.monotonic() < deadline:
                    msg = await asyncio.wait_for(ws.recv(), 2.0)
                    if isinstance(msg, bytes):
                        audio_pkts += 1
                    else:
                        data = json.loads(msg)
                        if data.get('type') == 'tts' and data.get('state') == 'stop':
                            stops.append(data)
                            break
                self.assertEqual(len(stops), 1)
                self.assertFalse(stops[0].get('interrupted', False))
                self.assertEqual(audio_pkts, 4)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_mid_speech_stall_recovery_then_next_turn_no_repeated_audio(self):
        turn_counter = {'n': 0}

        class StallThenCleanProvider(MockProvider):
            def __init__(self, *args, **kwargs):
                super().__init__(*args, **kwargs)
                self._turn = 0

            async def cancel_turn(self):
                return None

            async def audio(self, pcm):
                if not self._auto_triggered:
                    self._auto_triggered = True
                    turn_counter['n'] += 1
                    self._turn = turn_counter['n']
                    if self._turn == 1:
                        await self.queue.put(('text', 'Lượt một bị treo'))
                        await self.queue.put(('audio', bytes(24000 * 120 // 1000 * 2)))
                        # Omit done intentionally to trigger stall watchdog.
                    else:
                        await self.queue.put(('text', 'Lượt hai hoàn chỉnh'))
                        await self.queue.put(('audio', bytes(24000 * 120 // 1000 * 2)))
                        await self.queue.put(('done', None))

            async def events(self):
                while True:
                    ev = await self.queue.get()
                    yield ev

        gw = Gateway(
            Config(TOKEN, port=0, idle_seconds=5, max_seconds=12, speaking_stall_seconds=1.0, tts_start_lead_ms=10),
            provider_factory=StallThenCleanProvider,
        )
        srv = await gw.serve()
        url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'
        try:
            with Codec(16000, True) as enc:
                opus_pkt = enc.encode(bytes(1920))
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                await ws.send(pack_frame(2, opus_pkt, 0))
                turn1_audio = 0
                got_interrupted_stop = False
                deadline = time.monotonic() + 4.0
                while time.monotonic() < deadline:
                    msg = await asyncio.wait_for(ws.recv(), 2.5)
                    if isinstance(msg, bytes):
                        turn1_audio += 1
                    else:
                        data = json.loads(msg)
                        if data.get('type') == 'tts' and data.get('state') == 'stop':
                            got_interrupted_stop = data.get('interrupted') is True
                            break
                self.assertTrue(got_interrupted_stop)
                self.assertEqual(turn1_audio, 2)
            deadline = time.monotonic() + 2.0
            while gw.active and time.monotonic() < deadline:
                await asyncio.sleep(0.01)
            self.assertFalse(gw.active)

            # Reconnect for turn 2 and verify clean playback with zero leftover audio from turn 1.
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                session = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({
                    'type': 'listen', 'state': 'start', 'mode': 'realtime', 'session_id': session
                }))
                await ws.send(pack_frame(2, opus_pkt, 0))
                turn2_audio = 0
                sentences = []
                got_clean_stop = False
                deadline = time.monotonic() + 3.0
                while time.monotonic() < deadline:
                    msg = await asyncio.wait_for(ws.recv(), 2.0)
                    if isinstance(msg, bytes):
                        turn2_audio += 1
                    else:
                        data = json.loads(msg)
                        if data.get('type') == 'tts' and data.get('state') == 'sentence_start':
                            sentences.append(data.get('text'))
                        if data.get('type') == 'tts' and data.get('state') == 'stop':
                            got_clean_stop = not data.get('interrupted', False)
                            break
                self.assertTrue(got_clean_stop)
                self.assertEqual(turn2_audio, 2)
                self.assertEqual(sentences, ['Lượt hai hoàn chỉnh'])
        finally:
            srv.close()
            await srv.wait_closed()


class WakeLatencyGreetingAndReliabilityTest(unittest.IsolatedAsyncioTestCase):
    async def _start(self, cfg, factory=None):
        gw = Gateway(cfg, provider_factory=factory)
        srv = await gw.serve().__aenter__()
        url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'
        return gw, srv, url

    async def _hello(self, ws, wake_id='', version=2):
        payload = {
            'type': 'hello',
            'transport': 'websocket',
            'version': version,
            'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
        }
        if wake_id:
            payload['wake_id'] = wake_id
        await ws.send(json.dumps(payload))
        return json.loads(await asyncio.wait_for(ws.recv(), 2.0))

    async def test_wake_greeting_on_dedup_and_off(self):
        created = []

        def make_prov():
            p = MockProvider(auto_trigger_frames=100, greeting_text='Chào bạn, Nemo nghe.')
            created.append(p)
            return p

        # 1. Default OFF: listen.detect produces zero greeting audio.
        gw_off, srv_off, url_off = await self._start(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, wake_greeting_enabled=False, tts_start_lead_ms=10),
            factory=make_prov,
        )
        try:
            async with connect(url_off, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_off_001')
                self.assertEqual(hello['wake_id'], 'wk_off_001')
                self.assertFalse(hello['wake_greeting_enabled'])
                await ws.send(json.dumps({
                    'session_id': hello['session_id'], 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': 'wk_off_001', 'greeting': True,
                }))
                with self.assertRaises(TimeoutError):
                    await asyncio.wait_for(ws.recv(), 0.25)
            await asyncio.sleep(0.05)
            self.assertEqual(created[-1].greeting_count, 0)
        finally:
            srv_off.close()
            await srv_off.wait_closed()

        # 2. ON: listen.detect emits brief greeting ONCE, deduplicates same wake_id.
        gw_on, srv_on, url_on = await self._start(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, wake_greeting_enabled=True, tts_start_lead_ms=10),
            factory=make_prov,
        )
        try:
            async with connect(url_on, additional_headers={'Authorization': f'Bearer {TOKEN}', 'X-Nemo-Wake-Id': 'wk_on_001'}) as ws:
                hello = await self._hello(ws, wake_id='wk_on_001')
                self.assertTrue(hello['wake_greeting_enabled'])
                sid = hello['session_id']
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': 'wk_on_001', 'greeting': True,
                }))
                # Duplicate wake_id must be ignored.
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': 'wk_on_001', 'greeting': True,
                }))
                events = []
                got_bin = 0
                while True:
                    m = await asyncio.wait_for(ws.recv(), 2.0)
                    if isinstance(m, bytes):
                        got_bin += 1
                    else:
                        d = json.loads(m)
                        events.append((d['type'], d.get('state'), d.get('text')))
                        if d.get('type') == 'tts' and d.get('state') == 'stop':
                            break
                self.assertGreater(got_bin, 0)
                self.assertEqual(sum(1 for e in events if e[:2] == ('tts', 'start')), 1)
                self.assertTrue(any(e[0] == 'tts' and e[1] == 'sentence_start' and 'Chào' in (e[2] or '') for e in events))
                # Must not emit fake user STT for wake greeting.
                self.assertFalse(any(e[0] == 'stt' for e in events))
            await asyncio.sleep(0.05)
            self.assertEqual(gw_on.recent_metrics[-1]['greeting_triggered'], 1)
            self.assertEqual(gw_on.recent_metrics[-1]['greeting_deduped'], 1)
            self.assertIsNotNone(gw_on.recent_metrics[-1]['greeting_first_audio_ms'])
        finally:
            srv_on.close()
            await srv_on.wait_closed()

    async def test_wake_greeting_suppressed_by_user_speech(self):
        import math, struct
        created = []

        def make_prov():
            p = MockProvider(auto_trigger_frames=50, setup_delay_s=0.15)
            created.append(p)
            return p

        gw, srv, url = await self._start(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, wake_greeting_enabled=True, tts_start_lead_ms=10),
            factory=make_prov,
        )
        try:
            loud_pcm = b''.join(struct.pack('<h', int(6000 * math.sin(2 * math.pi * 300 * i / 16000))) for i in range(960))
            with Codec(16000, True) as enc:
                loud_pkt = enc.encode(loud_pcm)
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_sup_001')
                sid = hello['session_id']
                # User starts speaking BEFORE listen.detect lands during provider setup.
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                await ws.send(pack_frame(2, loud_pkt, 0))
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': 'wk_sup_001', 'greeting': True,
                }))
                await asyncio.sleep(0.35)
                self.assertEqual(created[-1].greeting_count, 0)
            await asyncio.sleep(0.05)
            self.assertEqual(gw.recent_metrics[-1]['greeting_suppressed'], 1)
            self.assertEqual(gw.recent_metrics[-1]['greeting_triggered'], 0)
            # First user speech frame must have been preserved and received.
            self.assertGreaterEqual(gw.recent_metrics[-1]['input_frames'], 1)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_wake_greeting_ignores_single_low_rms_spike_and_clears_preroll(self):
        import math, struct
        created = []

        def make_prov():
            p = MockProvider(auto_trigger_frames=50, setup_delay_s=0.12)
            created.append(p)
            return p

        gw, srv, url = await self._start(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, wake_greeting_enabled=True, tts_start_lead_ms=10),
            factory=make_prov,
        )
        try:
            # Peak ~990 -> RMS ~700: above old 450 threshold, below new 1800 immediate threshold.
            spike_pcm = b''.join(struct.pack('<h', int(990 * math.sin(2 * math.pi * 300 * i / 16000))) for i in range(960))
            quiet_pcm = bytes(1920)
            with Codec(16000, True) as enc:
                spike_pkt = enc.encode(spike_pcm)
                quiet_pkt = enc.encode(quiet_pcm)
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_spike_001')
                sid = hello['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                await ws.send(pack_frame(2, spike_pkt, 0))
                await ws.send(pack_frame(2, quiet_pkt, 60))
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': 'wk_spike_001', 'greeting': True,
                }))
                await asyncio.sleep(0.35)
                self.assertEqual(created[-1].greeting_count, 1)
                # Stale Connecting preroll cleared before greeting trigger.
                self.assertEqual(created[-1].received, 0)
            await asyncio.sleep(0.05)
            self.assertEqual(gw.recent_metrics[-1]['greeting_triggered'], 1)
            self.assertEqual(gw.recent_metrics[-1]['greeting_suppressed'], 0)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_wake_greeting_suppressed_by_sustained_moderate_speech(self):
        import math, struct
        created = []

        def make_prov():
            p = MockProvider(auto_trigger_frames=50, setup_delay_s=0.15)
            created.append(p)
            return p

        gw, srv, url = await self._start(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, wake_greeting_enabled=True, tts_start_lead_ms=10),
            factory=make_prov,
        )
        try:
            # Peak ~1273 -> RMS ~900: 4 consecutive frames (240 ms) must suppress & keep audio.
            mod_pcm = b''.join(struct.pack('<h', int(1273 * math.sin(2 * math.pi * 300 * i / 16000))) for i in range(960))
            with Codec(16000, True) as enc:
                mod_pkt = enc.encode(mod_pcm)
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_mod_001')
                sid = hello['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                for i in range(4):
                    await ws.send(pack_frame(2, mod_pkt, i * 60))
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': 'wk_mod_001', 'greeting': True,
                }))
                await asyncio.sleep(0.35)
                self.assertEqual(created[-1].greeting_count, 0)
                self.assertEqual(created[-1].received, 4 * len(mod_pcm))
            await asyncio.sleep(0.05)
            self.assertEqual(gw.recent_metrics[-1]['greeting_suppressed'], 1)
            self.assertEqual(gw.recent_metrics[-1]['greeting_triggered'], 0)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_wake_greeting_ignores_short_chime_echo_burst(self):
        import math, struct
        created = []

        class SlowGreetProvider(MockProvider):
            async def trigger_wake_greeting(self, wake_word='Nemo', wake_id=''):
                self.greeting_count += 1
                await self._emit_mock_turn(text='Hí! Nemo đây nè!', tone_ms=360, include_stt=False)

        def make_prov():
            p = SlowGreetProvider(auto_trigger_frames=100, setup_delay_s=0.10)
            created.append(p)
            return p

        gw, srv, url = await self._start(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10, wake_greeting_enabled=True, tts_start_lead_ms=0),
            factory=make_prov,
        )
        try:
            # Peak ~4030 -> RMS ~2850: matches real DB-001 wake_ack chime / self-echo spikes (2793..2892).
            echo_pcm = b''.join(struct.pack('<h', int(4030 * math.sin(2 * math.pi * 440 * i / 16000))) for i in range(960))
            quiet_pcm = bytes(1920)
            with Codec(16000, True) as enc:
                echo_pkt = enc.encode(echo_pcm)
                quiet_pkt = enc.encode(quiet_pcm)
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_echo_001')
                sid = hello['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                # 2 chime frames before listen.detect
                await ws.send(pack_frame(2, echo_pkt, 0))
                await ws.send(pack_frame(2, echo_pkt, 60))
                await ws.send(pack_frame(2, quiet_pkt, 120))
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': 'wk_echo_001', 'greeting': True,
                }))
                saw_audio = False
                saw_stop = False
                async with asyncio.timeout(2.5):
                    while not saw_stop:
                        ev = await ws.recv()
                        if isinstance(ev, bytes):
                            if not saw_audio:
                                saw_audio = True
                                # 1 self-echo spike during active greeting must NOT kill greeting.
                                await ws.send(pack_frame(2, echo_pkt, 180))
                        else:
                            d = json.loads(ev)
                            if d.get('type') == 'tts' and d.get('state') == 'stop':
                                self.assertFalse(d.get('interrupted', False))
                                saw_stop = True
                self.assertTrue(saw_audio and saw_stop)
            await asyncio.sleep(0.05)
            m = gw.recent_metrics[-1]
            self.assertEqual(m['greeting_triggered'], 1)
            self.assertEqual(m['greeting_suppressed'], 0)
            self.assertEqual(m['barge_in_count'], 0)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_user_pcm_interrupts_wake_greeting_without_explicit_abort(self):
        import math, struct

        class LongGreeting(MockProvider):
            async def trigger_wake_greeting(self, wake_word='Nemo', wake_id=''):
                await self._emit_mock_turn(tone_ms=1600, include_stt=False)

        provider = LongGreeting(auto_trigger_frames=100)
        gw, srv, url = await self._start(
            Config(TOKEN, port=0, idle_seconds=3, max_seconds=10,
                   wake_greeting_enabled=True, tts_start_lead_ms=0, pacing_enabled=True),
            factory=lambda: provider,
        )
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wake_pcm_001')
                sid = hello['session_id']
                await ws.send(json.dumps({'session_id':sid, 'type':'listen', 'state':'detect',
                                          'wake_id':'wake_pcm_001'}))
                async with asyncio.timeout(2):
                    while not isinstance(await ws.recv(), bytes):
                        pass
                with Codec(16000, True) as enc:
                    pcm = b''.join(struct.pack('<h', int(6000 * math.sin(i * .127))) for i in range(960))
                    await ws.send(pack_frame(2, enc.encode(pcm), 0))
                async with asyncio.timeout(.25):
                    while True:
                        event = await ws.recv()
                        if isinstance(event, str) and json.loads(event).get('state') == 'stop':
                            break
                with self.assertRaises(TimeoutError):
                    await asyncio.wait_for(ws.recv(), .16)
                self.assertEqual(provider.received, len(pcm))
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_greeting_rotates_short_preset_lines(self):
        from nemo_gateway.providers import WAKE_LINES
        for voice in ('Zephyr', 'Sadachbia'):
            adapter = GeminiProvider('fixture', voice=voice)
            prompts = []
            async def collect(payload):
                prompts.append(payload['clientContent']['turns'][0]['parts'][0]['text'])
            adapter._send = collect
            for wake in range(3):
                await adapter.trigger_wake_greeting(wake_id=f'wake_{wake:03}')
            self.assertEqual(len(set(prompts)), 3)
            self.assertTrue(all('The user is not Nemo' in prompt for prompt in prompts))
            self.assertTrue(all(any(line in prompt for prompt in prompts) for line in WAKE_LINES[voice]))

    async def test_warm_ws_standby_closes_paid_provider_on_idle(self):
        created = []

        def make_prov():
            p = MockProvider(auto_trigger_frames=1, tone_ms=60)
            created.append(p)
            return p

        gw, srv, url = await self._start(
            Config(
                TOKEN, port=0, idle_seconds=5, provider_idle_seconds=2, warm_standby_seconds=5,
                max_seconds=20, tts_start_lead_ms=10,
            ),
            factory=make_prov,
        )
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_sb_001')
                sid = hello['session_id']
                self.assertEqual(hello.get('warm_standby_sec'), 5)
                self.assertEqual(hello.get('provider_idle_sec'), 2)
                # Wait past provider_idle_seconds (2s) so gateway closes paid provider while keeping WS open.
                stby_msg = json.loads(await asyncio.wait_for(ws.recv(), 3.5))
                self.assertEqual(stby_msg, {'type': 'session', 'session_id': sid, 'state': 'standby'})
                self.assertTrue(created[0].closed)
                # Explicit session.resume reuses the warm WS and starts a fresh provider.
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_sb_002',
                }))
                resumed_msg = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                self.assertEqual(resumed_msg['type'], 'session')
                self.assertEqual(resumed_msg['state'], 'resumed')
                self.assertEqual(resumed_msg['wake_id'], 'wk_sb_002')
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920)), 0))
                saw_stop = False
                while not saw_stop:
                    m = await asyncio.wait_for(ws.recv(), 3.0)
                    if isinstance(m, str):
                        d = json.loads(m)
                        if d.get('type') == 'tts' and d.get('state') == 'stop':
                            saw_stop = True
                self.assertTrue(saw_stop)
                self.assertGreaterEqual(len(created), 2)
            await asyncio.sleep(0.05)
            m = gw.recent_metrics[-1]
            self.assertGreaterEqual(m['provider_idle_closed'], 1)
            self.assertGreaterEqual(m['warm_ws_reused'], 1)
            self.assertGreaterEqual(m['provider_sessions'], 2)
            self.assertGreater(m['ws_standby_ms'], 0)
            self.assertGreater(m['provider_active_ms'], 0)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_warm_standby_ignores_stale_audio_and_resets_activity_on_resume(self):
        created = []

        def make_prov():
            p = MockProvider(auto_trigger_frames=100, tone_ms=60, greeting_text='Ơi, Nemo nghe nè!')
            created.append(p)
            return p

        gw, srv, url = await self._start(
            Config(
                TOKEN, port=0, idle_seconds=5, provider_idle_seconds=2, warm_standby_seconds=5,
                max_seconds=20, wake_greeting_enabled=True, tts_start_lead_ms=10,
            ),
            factory=make_prov,
        )
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_sb_spin_1')
                sid = hello['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'standby'}))
                stby = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                self.assertEqual(stby['state'], 'standby')
                # Duplicate listen.standby while already in standby must be a no-op.
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'standby'}))
                await asyncio.sleep(0.15)
                # Wait past provider_idle_seconds so last_activity is stale (>2s old).
                await asyncio.sleep(2.05)
                # Stale in-flight binary frames MUST NOT wake standby or trigger spin loop.
                with Codec(16000, True) as enc:
                    pkt = enc.encode(bytes(1920))
                    for i in range(4):
                        await ws.send(pack_frame(2, pkt, i * 60))
                await asyncio.sleep(0.3)
                self.assertEqual(len(created), 1)
                # Explicit resume resets last_activity and allows greeting without re-entering standby.
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_sb_spin_2',
                }))
                resumed = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                self.assertEqual(resumed['state'], 'resumed')
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': 'wk_sb_spin_2', 'greeting': True,
                }))
                saw_stop = False
                async with asyncio.timeout(3.0):
                    while not saw_stop:
                        ev = await ws.recv()
                        if isinstance(ev, str):
                            d = json.loads(ev)
                            self.assertNotEqual(d.get('state'), 'standby')
                            if d.get('type') == 'tts' and d.get('state') == 'stop':
                                saw_stop = True
                self.assertTrue(saw_stop)
            await asyncio.sleep(0.05)
            m = gw.recent_metrics[-1]
            self.assertEqual(m['provider_idle_closed'], 1)
            self.assertEqual(m['warm_ws_reused'], 1)
            self.assertEqual(m['greeting_triggered'], 1)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_warm_standby_resume_denies_revoked_owner_config_or_quota(self):
        secret = 'test-standby-auth-secret-32chars!'
        dev_id = 'db001-sb'
        tok = derive_device_token(secret, dev_id, 1)

        for case_name, resume_resp, expected_code, expected_reason in [
            ('revoked_token', (401, {'ok': False, 'allowed': False, 'reason': 'token_revoked'}), 1008, 'token_revoked'),
            ('quota_exhausted', (429, {'ok': False, 'allowed': False, 'reason': 'device_quota_exceeded'}), 1013, 'device_quota_exceeded'),
            ('config_changed', (200, {
                'ok': True, 'allowed': True, 'device_id': dev_id,
                'remaining_device_sec': 600, 'remaining_fleet_sec': 1200,
                'config': {'voice': 'Kore', 'model': 'gemini-live-1', 'language': 'vi-VN', 'preset': 'vi_general'},
                'snapshot': {'schema_version': 1, 'ownership_epoch': 2, 'dsp_profile': 'bypass', 'voice': 'Kore', 'model': 'gemini-live-1', 'language': 'vi-VN', 'snapshot_hash': 'h2'},
            }), 1008, 'config_changed'),
        ]:
            with self.subTest(case=case_name):
                auth_calls = 0
                created = []

                async def control_cb(path, payload, timeout=4.0):
                    nonlocal auth_calls
                    _ = (payload, timeout)
                    if path == '/api/internal/voice-gateway/authorize':
                        auth_calls += 1
                        if auth_calls == 1:
                            return 200, {
                                'ok': True, 'allowed': True, 'device_id': dev_id,
                                'remaining_device_sec': 600, 'remaining_fleet_sec': 1200,
                                'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN', 'preset': 'vi_general'},
                                'snapshot': {'schema_version': 1, 'ownership_epoch': 1, 'dsp_profile': 'bypass', 'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN', 'snapshot_hash': 'h1'},
                            }
                        return resume_resp
                    return 200, {'ok': True}

                def make_prov():
                    p = MockProvider(auto_trigger_frames=50)
                    created.append(p)
                    return p

                cfg = Config(
                    token='', control_url='https://mock.ctrl', control_secret=secret,
                    port=0, idle_seconds=10, provider_idle_seconds=5, warm_standby_seconds=10,
                    max_seconds=30, auth_cache_ttl_s=300,
                )
                gw = Gateway(cfg, provider_factory=make_prov, control_client=control_cb)
                srv = await gw.serve().__aenter__()
                url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'
                try:
                    async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': dev_id}) as ws:
                        hello = await self._hello(ws, wake_id='wk_rev_001')
                        sid = hello['session_id']
                        await asyncio.sleep(0.05)
                        # Client explicitly puts session in warm standby.
                        await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'standby'}))
                        stby = json.loads(await asyncio.wait_for(ws.recv(), 2.0))
                        self.assertEqual(stby['state'], 'standby')
                        self.assertTrue(created[0].closed)
                        # Attempt resume after revocation/change -> MUST synchronously re-auth and FAIL CLOSED.
                        await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_rev_002'}))
                        with self.assertRaises(ConnectionClosed) as exc:
                            await asyncio.wait_for(ws.recv(), 2.0)
                        self.assertEqual(exc.exception.rcvd.code, expected_code)
                    await asyncio.sleep(0.05)
                    self.assertEqual(auth_calls, 2)
                    self.assertEqual(len(created), 1)  # MUST NOT start a second provider!
                    self.assertEqual(gw.recent_metrics[-1]['reason'], expected_reason)
                finally:
                    srv.close()
                    await srv.wait_closed()

    async def test_greeting_never_persists_user_transcript_and_concurrent_sessions(self):
        secret = 'test-concurrent-secret-32chars!!'
        synced_transcripts = []

        async def control_cb(path, payload, timeout=4.0):
            _ = timeout
            if path == '/api/internal/voice-gateway/authorize':
                dev = payload['device_id']
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': dev,
                    'remaining_device_sec': 600, 'remaining_fleet_sec': 2400,
                    'config': {'voice': '', 'model': 'gemini-live-1', 'language': 'vi-VN', 'preset': 'vi_general', 'wake_greeting_enabled': True},
                }
            if path == '/api/internal/voice-gateway/transcript':
                synced_transcripts.append(payload)
            return 200, {'ok': True}

        cfg = Config(
            token='', control_url='https://mock.ctrl', control_secret=secret,
            port=0, max_concurrent_sessions=4, idle_seconds=5, max_seconds=15,
            tts_start_lead_ms=10,
        )
        gw = Gateway(cfg, provider_factory=lambda: MockProvider(auto_trigger_frames=100), control_client=control_cb)
        srv = await gw.serve().__aenter__()
        url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'

        async def run_client(idx):
            dev = f'db-conc-{idx}'
            tok = derive_device_token(secret, dev, 1)
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': dev}) as ws:
                hello = await self._hello(ws, wake_id=f'wk_conc_{idx}')
                sid = hello['session_id']
                await ws.send(json.dumps({
                    'session_id': sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': f'wk_conc_{idx}', 'greeting': True,
                }))
                got_stop = False
                while not got_stop:
                    m = await asyncio.wait_for(ws.recv(), 3.0)
                    if isinstance(m, str):
                        d = json.loads(m)
                        self.assertNotEqual(d.get('type'), 'stt')
                        if d.get('type') == 'tts' and d.get('state') == 'stop':
                            got_stop = True
                self.assertTrue(got_stop)

        try:
            await asyncio.gather(*(run_client(i) for i in range(4)))
            await asyncio.sleep(0.1)
            # Zero user transcripts generated from wake greeting!
            self.assertFalse(any(t.get('role') == 'user' for t in synced_transcripts))
            self.assertTrue(any(t.get('role') == 'assistant' for t in synced_transcripts))
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_provider_send_timeout_classifies_gemini_fault(self):
        class HangingProvider(MockProvider):
            async def audio(self, pcm):
                _ = pcm
                await asyncio.sleep(5.0)

        gw, srv, url = await self._start(
            Config(TOKEN, port=0, idle_seconds=5, max_seconds=10, provider_send_timeout_s=0.5),
            factory=HangingProvider,
        )
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_hang_001')
                sid = hello['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920)), 0))
                with self.assertRaises(ConnectionClosed):
                    while True:
                        await asyncio.wait_for(ws.recv(), 2.5)
            await asyncio.sleep(0.05)
            m = gw.recent_metrics[-1]
            self.assertEqual(m['reason'], 'provider_send_timeout')
            self.assertEqual(m['fault_domain'], 'provider_gemini')
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_upstream_backpressure_never_blocks_abort(self):
        class SlowProvider(MockProvider):
            async def audio(self, pcm):
                _ = pcm
                await asyncio.sleep(0.15)

            async def cancel_turn(self):
                await super().cancel_turn()

        gw, srv, url = await self._start(
            Config(TOKEN, port=0, idle_seconds=5, max_seconds=10, tts_start_lead_ms=10),
            factory=SlowProvider,
        )
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {TOKEN}'}) as ws:
                hello = await self._hello(ws, wake_id='wk_bp_001')
                sid = hello['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                with Codec(16000, True) as enc:
                    pkt = enc.encode(bytes(1920))
                    # Flood 30 frames past upstream_queue(maxsize=16).
                    for i in range(30):
                        await ws.send(pack_frame(2, pkt, i * 60))
                t0 = time.monotonic()
                await ws.send(json.dumps({'session_id': sid, 'type': 'abort', 'reason': 'wake_word_detected'}))
                await asyncio.sleep(0.05)
                self.assertLess(time.monotonic() - t0, 1.0)
            await asyncio.sleep(0.05)
            self.assertGreater(gw.recent_metrics[-1]['upstream_dropped'], 0)
        finally:
            srv.close()
            await srv.wait_closed()


class InstantConnectTest(unittest.IsolatedAsyncioTestCase):
    async def _start(self, cfg, factory=MockProvider, control_post=None):
        gw = Gateway(cfg, provider_factory=factory)
        if control_post is not None:
            gw._control_post = control_post
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        return gw, srv, f'ws://127.0.0.1:{port}/voice'

    async def test_preconnect_idle_zero_provider_zero_billing_and_heartbeat_survives_max_duration(self):
        created = 0
        usage_posts = []

        class CountingProvider(MockProvider):
            def __init__(self, *args, **kwargs):
                nonlocal created
                created += 1
                super().__init__(*args, **kwargs)

        secret = 's' * 32
        tok = derive_device_token(secret, 'deskbot-01', 1)

        async def control_post(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                    'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                    'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN', 'idle_seconds': 5, 'max_seconds': 10},
                }
            if path == '/api/internal/voice-gateway/usage':
                usage_posts.append(payload)
            return 200, {'ok': True}

        cfg = Config(
            TOKEN, port=0, idle_seconds=5, max_seconds=10,
            provider_idle_seconds=2, warm_standby_seconds=15,
            instant_connect=True, heartbeat_seconds=5,
            control_url='http://127.0.0.1:9', control_secret=secret,
        )
        gw, srv, url = await self._start(cfg, factory=CountingProvider, control_post=control_post)
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                hello = json.loads(await asyncio.wait_for(ws.recv(), 2))
                self.assertTrue(hello.get('instant_connect'))
                self.assertTrue(hello.get('preconnect'))
                self.assertEqual(hello.get('heartbeat_sec'), 5)
                sid = hello['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'ping'}))
                pong = json.loads(await asyncio.wait_for(ws.recv(), 2))
                self.assertEqual((pong.get('type'), pong.get('state')), ('session', 'pong'))
                await asyncio.sleep(0.5)
                self.assertEqual(created, 0)
            await asyncio.sleep(0.1)
            self.assertEqual(usage_posts, [])
            m = gw.recent_metrics[-1]
            self.assertTrue(m['preconnect_mode'])
            self.assertEqual(m['provider_sessions'], 0)
            self.assertEqual(m['billed_active_sec'], 0)
            self.assertEqual(m['idle_pings_rx'], 1)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_instant_resume_fast_transport_concurrent_reauth_and_preroll_preserved(self):
        received_audio = []
        usage_posts = []
        auth_calls = 0

        class CaptureProvider(MockProvider):
            async def start(self):
                await asyncio.sleep(0.12)

            async def audio(self, pcm):
                received_audio.append(len(pcm))
                if not self._auto_triggered and len(received_audio) >= 2:
                    self._auto_triggered = True
                    await self.queue.put(('text', 'Chào bạn'))
                    await self.queue.put(('audio', bytes(24000 * 120 // 1000 * 2)))
                    await self.queue.put(('done', None))

        secret = 's' * 32
        tok = derive_device_token(secret, 'deskbot-01', 1)

        async def control_post(path, payload, timeout=4.0):
            nonlocal auth_calls
            if path == '/api/internal/voice-gateway/authorize':
                auth_calls += 1
                if auth_calls >= 2:
                    await asyncio.sleep(0.35)
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                    'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                    'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN', 'idle_seconds': 5, 'max_seconds': 30},
                }
            if path == '/api/internal/voice-gateway/usage':
                usage_posts.append(payload)
            return 200, {'ok': True}

        cfg = Config(
            TOKEN, port=0, idle_seconds=5, max_seconds=30,
            provider_idle_seconds=2, warm_standby_seconds=30,
            instant_connect=True, tts_start_lead_ms=10,
            control_url='http://127.0.0.1:9', control_secret=secret,
        )
        gw, srv, url = await self._start(cfg, factory=CaptureProvider, control_post=control_post)
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                sid = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await asyncio.sleep(0.1)
                t0 = time.monotonic()
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_ic_1'}))
                resumed = json.loads(await asyncio.wait_for(ws.recv(), 1))
                resume_rtt_ms = (time.monotonic() - t0) * 1000
                self.assertEqual((resumed.get('type'), resumed.get('state')), ('session', 'resumed'))
                self.assertLess(resume_rtt_ms, 80.0)
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                with Codec(16000, True) as enc:
                    pkt = enc.encode(bytes(1920))
                    await ws.send(pack_frame(2, pkt, 0))
                    await ws.send(pack_frame(2, pkt, 60))
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'stop'}))
                saw_audio = False
                for _ in range(25):
                    msg = await asyncio.wait_for(ws.recv(), 2.0)
                    if isinstance(msg, bytes):
                        saw_audio = True
                        break
                self.assertTrue(saw_audio)
                self.assertGreaterEqual(len(received_audio), 2)
                # Return to standby and verify active segment billing only (not idle).
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'standby'}))
                await asyncio.sleep(0.2)
            await asyncio.sleep(0.1)
            self.assertEqual(auth_calls, 2)
            self.assertGreaterEqual(len(usage_posts), 1)
            self.assertTrue(usage_posts[0]['session_id'].endswith('_s1'))
            self.assertGreaterEqual(usage_posts[0]['duration_sec'], 1)
            m = gw.recent_metrics[-1]
            self.assertLess(m['transport_ready_ms'], 50.0)
            self.assertGreaterEqual(m['reauth_ms'], 300.0)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_instant_resume_revocation_blocks_audio_and_tts(self):
        provider_audio_calls = 0
        auth_calls = 0

        class SpyProvider(MockProvider):
            async def start(self):
                await asyncio.sleep(0.05)

            async def audio(self, pcm):
                nonlocal provider_audio_calls
                provider_audio_calls += 1
                await self.queue.put(('audio', bytes(24000 * 60 // 1000 * 2)))
                await self.queue.put(('done', None))

        secret = 's' * 32
        tok = derive_device_token(secret, 'deskbot-01', 1)

        async def control_post(path, payload, timeout=4.0):
            nonlocal auth_calls
            if path == '/api/internal/voice-gateway/authorize':
                auth_calls += 1
                if auth_calls == 1:
                    return 200, {
                        'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                        'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                        'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN'},
                    }
                await asyncio.sleep(0.15)
                return 403, {'ok': False, 'allowed': False, 'reason': 'revoked'}
            return 200, {'ok': True}

        cfg = Config(
            TOKEN, port=0, idle_seconds=5, max_seconds=30,
            provider_idle_seconds=2, warm_standby_seconds=30,
            instant_connect=True,
            control_url='http://127.0.0.1:9', control_secret=secret,
        )
        gw, srv, url = await self._start(cfg, factory=SpyProvider, control_post=control_post)
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                sid = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_rev_1'}))
                _ = json.loads(await asyncio.wait_for(ws.recv(), 1))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920)), 0))
                saw_binary = False
                try:
                    while True:
                        msg = await asyncio.wait_for(ws.recv(), 2.0)
                        if isinstance(msg, bytes):
                            saw_binary = True
                except ConnectionClosed as exc:
                    self.assertEqual(exc.rcvd.code if exc.rcvd else 0, 1008)
                self.assertFalse(saw_binary)
                self.assertEqual(provider_audio_calls, 0)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_idle_control_connections_do_not_exhaust_active_dialogue_slots(self):
        secret = 's' * 32
        tok1 = derive_device_token(secret, 'deskbot-01', 1)
        tok2 = derive_device_token(secret, 'deskbot-02', 1)
        tok3 = derive_device_token(secret, 'deskbot-03', 1)
        tok4 = derive_device_token(secret, 'deskbot-04', 1)

        async def control_post(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                dev = payload.get('device_id') or 'deskbot-01'
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': dev,
                    'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                    'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN'},
                }
            return 200, {'ok': True}

        cfg = Config(
            TOKEN, port=0, idle_seconds=5, max_seconds=30,
            provider_idle_seconds=5, warm_standby_seconds=30,
            max_concurrent_sessions=1, max_idle_connections=4,
            instant_connect=True,
            instant_connect_devices=('deskbot-01', 'deskbot-02', 'deskbot-03'),
            control_url='http://127.0.0.1:9', control_secret=secret,
        )
        gw, srv, url = await self._start(cfg, control_post=control_post)
        try:
            async with (
                connect(url, additional_headers={'Authorization': f'Bearer {tok1}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws1,
                connect(url, additional_headers={'Authorization': f'Bearer {tok2}', 'X-Nemo-Device-Id': 'deskbot-02'}) as ws2,
                connect(url, additional_headers={'Authorization': f'Bearer {tok3}', 'X-Nemo-Device-Id': 'deskbot-03'}) as ws3,
            ):
                sids = []
                for ws in (ws1, ws2, ws3):
                    await ws.send(json.dumps({
                        'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                        'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                    }))
                    h = json.loads(await asyncio.wait_for(ws.recv(), 2))
                    self.assertTrue(h.get('preconnect'))
                    sids.append(h['session_id'])
                self.assertEqual(gw.idle_count, 3)
                self.assertEqual(gw.active_count, 0)

                # With 3 idle sockets held and max_concurrent_sessions=1, deskbot-04 must still get an active slot.
                async with connect(url, additional_headers={'Authorization': f'Bearer {tok4}', 'X-Nemo-Device-Id': 'deskbot-04'}) as ws4:
                    await ws4.send(json.dumps({
                        'type': 'hello', 'transport': 'websocket', 'version': 2,
                        'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                    }))
                    h4 = json.loads(await asyncio.wait_for(ws4.recv(), 2))
                    self.assertFalse(h4.get('instant_connect'))
                    self.assertEqual(gw.active_count, 1)
                    self.assertEqual(gw.idle_count, 3)

                    # While active slot is held, resuming ws1 fails cleanly with 1013 pilot busy.
                    await ws1.send(json.dumps({'session_id': sids[0], 'type': 'session', 'state': 'resume', 'wake_id': 'wk_busy_1'}))
                    with self.assertRaises(ConnectionClosed) as cm:
                        await asyncio.wait_for(ws1.recv(), 2)
                    self.assertEqual(cm.exception.rcvd.code if cm.exception.rcvd else 0, 1013)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_instant_connect_scoped_to_authenticated_db001_only(self):
        secret = 's' * 32
        tok1 = derive_device_token(secret, 'deskbot-01', 1)
        tok4 = derive_device_token(secret, 'deskbot-04', 1)
        created = 0

        class CountingProvider(MockProvider):
            def __init__(self, *args, **kwargs):
                nonlocal created
                created += 1
                super().__init__(*args, **kwargs)

        async def control_post(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                dev = payload.get('device_id') or 'deskbot-01'
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': dev,
                    'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                    'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN'},
                }
            return 200, {'ok': True}

        cfg = Config(
            TOKEN, port=0, idle_seconds=5, max_seconds=30,
            max_concurrent_sessions=2, max_idle_connections=4,
            instant_connect=True, instant_connect_devices=('deskbot-01',),
            control_url='http://127.0.0.1:9', control_secret=secret,
        )
        gw, srv, url = await self._start(cfg, factory=CountingProvider, control_post=control_post)
        try:
            # Spoofed header from deskbot-04 token claiming deskbot-01 must be rejected 1008.
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok4}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws_spoof:
                with self.assertRaises(ConnectionClosed) as cm:
                    await asyncio.wait_for(ws_spoof.recv(), 2)
                self.assertEqual(cm.exception.rcvd.code if cm.exception.rcvd else 0, 1008)

            # Authenticated deskbot-04 gets legacy behavior even if it requests preconnect.
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok4}', 'X-Nemo-Device-Id': 'deskbot-04'}) as ws4:
                await ws4.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                h4 = json.loads(await asyncio.wait_for(ws4.recv(), 2))
                self.assertFalse(h4.get('instant_connect'))
                self.assertFalse(h4.get('preconnect', False))
                await asyncio.sleep(0.05)
                self.assertEqual(created, 1)
                self.assertEqual(gw.active_count, 1)
                self.assertEqual(gw.idle_count, 0)

            # Authenticated deskbot-01 gets preconnect with zero extra provider creations.
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok1}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws1:
                await ws1.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                h1 = json.loads(await asyncio.wait_for(ws1.recv(), 2))
                self.assertTrue(h1.get('instant_connect'))
                self.assertTrue(h1.get('preconnect'))
                await asyncio.sleep(0.05)
                self.assertEqual(created, 1)
                self.assertEqual(gw.idle_count, 1)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_durable_usage_outbox_retries_timeouts_non2xx_and_persists_across_restart(self):
        import os
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            spool = os.path.join(td, 'usage_outbox.jsonl')
            secret = 's' * 32
            tok = derive_device_token(secret, 'deskbot-01', 1)
            attempts = []
            accepted = []
            mode = {'phase': 0}

            async def control_post(path, payload, timeout=4.0):
                if path == '/api/internal/voice-gateway/authorize':
                    return 200, {
                        'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                        'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                        'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN'},
                    }
                if path == '/api/internal/voice-gateway/usage':
                    attempts.append((mode['phase'], payload['session_id']))
                    if mode['phase'] == 0:
                        mode['phase'] = 1
                        raise TimeoutError('simulated timeout')
                    if mode['phase'] == 1:
                        mode['phase'] = 2
                        return 503, {'ok': False, 'error': 'busy'}
                    if mode['phase'] == 2:
                        mode['phase'] = 3
                        return 500, {'ok': False, 'error': 'd1_error'}
                    accepted.append(payload)
                    return 200, {'ok': True}
                return 200, {'ok': True}

            cfg = Config(
                TOKEN, port=0, idle_seconds=5, max_seconds=30,
                instant_connect=True, usage_spool_path=spool, usage_retry_base_s=5.0,
                control_url='http://127.0.0.1:9', control_secret=secret,
            )
            gw1, srv1, url1 = await self._start(cfg, control_post=control_post)
            try:
                async with connect(url1, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                    await ws.send(json.dumps({
                        'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                        'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                    }))
                    sid = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                    await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_u_1'}))
                    _ = json.loads(await asyncio.wait_for(ws.recv(), 2))
                    await asyncio.sleep(0.08)
                    await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'standby'}))
                    while True:
                        msg = json.loads(await asyncio.wait_for(ws.recv(), 2))
                        if msg.get('type') == 'session' and msg.get('state') == 'standby':
                            break
                await asyncio.sleep(0.1)
                self.assertEqual(gw1._usage_outbox.pending_count(), 1)
                self.assertTrue(os.path.isfile(spool))
                # Retry through 503 and 500 on gw1.
                await gw1.flush_usage_outbox(force=True)
                self.assertEqual(gw1._usage_outbox.pending_count(), 1)
                await gw1.flush_usage_outbox(force=True)
                self.assertEqual(gw1._usage_outbox.pending_count(), 1)
            finally:
                srv1.close()
                await srv1.wait_closed()

            # Simulate Gateway restart loading persisted spool file.
            gw2 = Gateway(cfg)
            gw2._control_post = control_post
            self.assertEqual(gw2._usage_outbox.pending_count(), 1)
            delivered, pending = await gw2.flush_usage_outbox(force=True)
            self.assertEqual((delivered, pending), (1, 0))
            self.assertEqual(len(accepted), 1)
            self.assertTrue(accepted[0]['session_id'].endswith('_s1'))
            self.assertEqual(len({p[1] for p in attempts}), 1)

    async def test_simultaneous_wake_duplicate_resume_revocation_and_quota_exhaustion(self):
        secret = 's' * 32
        tok = derive_device_token(secret, 'deskbot-01', 1)

        # Case A: simultaneous wake burst + duplicate resume waits for fresh auth before audio/greeting.
        events = []
        auth_calls = 0

        class BarrierSpyProvider(MockProvider):
            async def start(self):
                await asyncio.sleep(0.02)

            async def audio(self, pcm):
                events.append(('audio', time.monotonic()))

            async def trigger_wake_greeting(self, wake_word, wake_id):
                events.append(('greeting', time.monotonic()))
                await self.queue.put(('audio', bytes(24000 * 60 // 1000 * 2)))
                await self.queue.put(('done', None))

        async def control_ok(path, payload, timeout=4.0):
            nonlocal auth_calls
            if path == '/api/internal/voice-gateway/authorize':
                auth_calls += 1
                if auth_calls >= 2:
                    await asyncio.sleep(0.25)
                    events.append(('auth_done', time.monotonic()))
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                    'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                    'config': {
                        'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN',
                        'wake_greeting_enabled': True,
                    },
                }
            return 200, {'ok': True}

        cfg = Config(
            TOKEN, port=0, idle_seconds=5, max_seconds=30,
            instant_connect=True, tts_start_lead_ms=10,
            control_url='http://127.0.0.1:9', control_secret=secret,
        )
        gw, srv, url = await self._start(cfg, factory=BarrierSpyProvider, control_post=control_ok)
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                sid = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                # Duplicate resume + simultaneous wake burst.
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_dup_1'}))
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_dup_1'}))
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime'}))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920)), 0))
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'detect', 'wake_id': 'wk_dup_1', 'text': 'Nemo', 'greeting': True}))
                saw_audio = False
                for _ in range(20):
                    msg = await asyncio.wait_for(ws.recv(), 2)
                    if isinstance(msg, bytes):
                        saw_audio = True
                        break
                self.assertTrue(saw_audio)
            await asyncio.sleep(0.1)
            self.assertEqual(auth_calls, 2)
            auth_ts = [t for k, t in events if k == 'auth_done'][0]
            prov_ts = [t for k, t in events if k in ('audio', 'greeting')]
            self.assertTrue(prov_ts)
            self.assertTrue(all(t >= auth_ts for t in prov_ts), f'provider called before auth: {events}')
            m = gw.recent_metrics[-1]
            self.assertEqual(m['warm_ws_reused'], 1)
            self.assertEqual(m['provider_sessions'], 1)
        finally:
            srv.close()
            await srv.wait_closed()

        # Case B: quota exhaustion (429) on resume blocks audio/greeting/applied and closes 1013.
        leaked = []
        applied_calls = 0
        q_auth = 0

        class QuotaSpyProvider(MockProvider):
            async def audio(self, pcm):
                leaked.append('audio')

            async def trigger_wake_greeting(self, wake_word, wake_id):
                leaked.append('greeting')

        async def control_quota(path, payload, timeout=4.0):
            nonlocal q_auth, applied_calls
            if path == '/api/internal/voice-gateway/authorize':
                q_auth += 1
                if q_auth == 1:
                    return 200, {
                        'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                        'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                        'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN', 'wake_greeting_enabled': True},
                    }
                await asyncio.sleep(0.12)
                return 429, {'ok': False, 'allowed': False, 'reason': 'device_quota_exceeded'}
            if path == '/api/internal/voice-gateway/applied':
                applied_calls += 1
            return 200, {'ok': True}

        gw_q, srv_q, url_q = await self._start(cfg, factory=QuotaSpyProvider, control_post=control_quota)
        try:
            async with connect(url_q, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                sid = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_q_1'}))
                with Codec(16000, True) as enc:
                    await ws.send(pack_frame(2, enc.encode(bytes(1920)), 0))
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'detect', 'wake_id': 'wk_q_1', 'text': 'Nemo', 'greeting': True}))
                saw_bin = False
                try:
                    while True:
                        msg = await asyncio.wait_for(ws.recv(), 2)
                        if isinstance(msg, bytes):
                            saw_bin = True
                except ConnectionClosed as exc:
                    self.assertEqual(exc.rcvd.code if exc.rcvd else 0, 1013)
                self.assertFalse(saw_bin)
                self.assertEqual(leaked, [])
                self.assertEqual(applied_calls, 0)
        finally:
            srv_q.close()
            await srv_q.wait_closed()

    async def test_listen_detect_waits_for_resume_reauth_and_provider_timeout_label(self):
        cfg = Config(
            host='127.0.0.1', port=0, token='t', key='k', provider='mock',
            control_url='http://control.local', control_secret='s' * 32,
            instant_connect=True, instant_connect_devices=frozenset({'deskbot-01'}),
            provider_idle_seconds=12, warm_standby_seconds=45,
        )
        tok = derive_device_token(cfg.control_secret, 'deskbot-01', 1)

        # Sub-case 1: greeting flips OFF -> ON between preconnect and resume; listen.detect during
        # in-flight reauth MUST wait for fresh /authorize and trigger the greeting once allowed.
        for initial_greet, fresh_greet, expect_triggered in [(False, True, 1), (True, False, 0)]:
            triggered = []
            auth_calls = 0

            class GreetingSpyProvider(MockProvider):
                async def trigger_wake_greeting(self, wake_word, wake_id):
                    triggered.append(wake_id)

            async def control_flip(path, payload, timeout=4.0):
                nonlocal auth_calls
                if path == '/api/internal/voice-gateway/authorize':
                    auth_calls += 1
                    greet_flag = initial_greet if auth_calls == 1 else fresh_greet
                    if auth_calls > 1:
                        await asyncio.sleep(0.12)
                    return 200, {
                        'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                        'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                        'config': {
                            'voice': 'Zephyr', 'model': 'gemini-live-1',
                            'language': 'vi-VN', 'wake_greeting_enabled': greet_flag,
                        },
                    }
                return 200, {'ok': True}

            gw, srv, url = await self._start(cfg, factory=GreetingSpyProvider, control_post=control_flip)
            try:
                async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                    await ws.send(json.dumps({
                        'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                        'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                    }))
                    sid = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                    await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_flip_1'}))
                    await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'detect', 'wake_id': 'wk_flip_1', 'text': 'Nemo', 'greeting': True}))
                    # Drain resumed + wait for reauth & provider start
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 2))
                    self.assertEqual(msg['state'], 'resumed')
                    await asyncio.sleep(0.30)
                    self.assertEqual(len(triggered), expect_triggered)
            finally:
                srv.close()
                await srv.wait_closed()

        # Sub-case 2: GeminiProvider.start() TimeoutError maps to ProviderError('provider_setup_timeout')
        # and Gateway classifies fault_domain='provider_gemini'.
        from nemo_gateway.providers import GeminiProvider
        from unittest.mock import patch

        async def _timeout_connect(*args, **kwargs):
            raise TimeoutError('simulated setup timeout')

        with patch('nemo_gateway.providers.connect', side_effect=_timeout_connect):
            gp = GeminiProvider(key='fake', model='gemini-live-1', language='vi-VN', voice='Zephyr')
            with self.assertRaises(ProviderError) as ctx:
                await gp.start()
            self.assertEqual(ctx.exception.code, 'provider_setup_timeout')

        class TimeoutProvider(MockProvider):
            async def start(self):
                raise ProviderError('provider_setup_timeout')

        cfg_no_ctrl = Config(host='127.0.0.1', port=0, token='t', key='k', provider='mock')
        gw_t, srv_t, url_t = await self._start(cfg_no_ctrl, factory=TimeoutProvider)
        try:
            async with connect(url_t, additional_headers={'Authorization': 'Bearer t'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                sid = json.loads(await asyncio.wait_for(ws.recv(), 2))['session_id']
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'auto'}))
                try:
                    await asyncio.wait_for(ws.recv(), 2)
                except ConnectionClosed as exc:
                    self.assertEqual(exc.rcvd.code if exc.rcvd else 0, 1011)
            await asyncio.sleep(0.05)
            rec = gw_t.recent_metrics[-1]
            self.assertEqual(rec['reason'], 'provider_setup_timeout')
            self.assertEqual(rec['fault_domain'], 'provider_gemini')
        finally:
            srv_t.close()
            await srv_t.wait_closed()

    async def test_hello_timeout_never_bills_zero_provider_session(self):
        usage_reports = []

        async def control_fn(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                    'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                    'config': {'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN'},
                }
            if path == '/api/internal/voice-gateway/usage':
                usage_reports.append(payload)
            return 200, {'ok': True}

        cfg = Config(
            host='127.0.0.1', port=0, token='t', key='k', provider='mock',
            control_url='http://control.local', control_secret='s' * 32,
            instant_connect=True, instant_connect_devices=frozenset({'deskbot-01'}),
            provider_idle_seconds=12, warm_standby_seconds=45,
        )
        tok = derive_device_token(cfg.control_secret, 'deskbot-01', 1)
        gw, srv, url = await self._start(cfg, control_post=control_fn)
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                # Never send client hello; server must close with hello_timeout and bill 0.
                try:
                    await asyncio.wait_for(ws.recv(), 7.0)
                except ConnectionClosed as exc:
                    self.assertEqual(exc.rcvd.code if exc.rcvd else 0, 1011)
            await asyncio.sleep(0.05)
            self.assertEqual(usage_reports, [])
            rec = gw.recent_metrics[-1]
            self.assertEqual(rec['reason'], 'hello_timeout')
            self.assertEqual(rec['billed_active_sec'], 0)
            self.assertEqual(rec['provider_sessions'], 0)
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_warm_standby_greeting_off_to_on_and_on_to_off(self):
        state = {'greet': False, 'auth_delay': 0.0}
        greetings = []

        class GreetProv(MockProvider):
            async def trigger_wake_greeting(self, wake_word='Nemo', wake_id=''):
                greetings.append((wake_word, wake_id))
                await super().trigger_wake_greeting(wake_word, wake_id)

        async def control_fn(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                if state['auth_delay'] > 0:
                    await asyncio.sleep(state['auth_delay'])
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                    'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                    'config': {
                        'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN',
                        'wake_greeting_enabled': state['greet'],
                    },
                }
            return 200, {'ok': True}

        secret = 's' * 32
        cfg = Config(
            TOKEN, port=0, control_url='http://control.local', control_secret=secret,
            instant_connect=True, instant_connect_devices=frozenset({'deskbot-01'}),
            provider_idle_seconds=12, warm_standby_seconds=45,
        )
        tok = derive_device_token(secret, 'deskbot-01', 1)
        gw, srv, url = await self._start(cfg, factory=GreetProv, control_post=control_fn)
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                hello = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
                sid = hello['session_id']
                self.assertFalse(hello['wake_greeting_enabled'])

                # Flip OFF -> ON during warm standby; client skips listen.detect using cached false flag.
                state['greet'] = True
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_off_to_on_1'}))
                r1 = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
                self.assertEqual((r1.get('type'), r1.get('state')), ('session', 'resumed'))
                r2 = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
                self.assertEqual((r2.get('type'), r2.get('state'), r2.get('wake_greeting_enabled')), ('session', 'resumed', True))
                await asyncio.sleep(0.2)
                self.assertEqual(greetings, [('Nemo', 'wk_off_to_on_1')])

                # Duplicate resume with same wake_id must not double-greet.
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_off_to_on_1'}))
                await asyncio.sleep(0.1)
                self.assertEqual(len(greetings), 1)

                # Enter standby, flip ON -> OFF; client sends listen.detect using cached true flag -> suppressed.
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'standby'}))
                for _ in range(20):
                    msg = await asyncio.wait_for(ws.recv(), 2.0)
                    if isinstance(msg, str) and json.loads(msg).get('state') == 'standby':
                        break
                state['greet'] = False
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_on_to_off_2'}))
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'detect', 'wake_id': 'wk_on_to_off_2', 'text': 'Nemo', 'greeting': True}))
                await asyncio.sleep(0.2)
                self.assertEqual(len(greetings), 1)

                # Flip OFF -> ON while user already spoke loudly -> suppressed, not greeted.
                await ws.send(json.dumps({'session_id': sid, 'type': 'listen', 'state': 'standby'}))
                for _ in range(20):
                    msg = await asyncio.wait_for(ws.recv(), 2.0)
                    if isinstance(msg, str) and json.loads(msg).get('state') == 'standby':
                        break
                state['greet'] = True
                state['auth_delay'] = 0.08
                await ws.send(json.dumps({'session_id': sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_off_to_on_early_3'}))
                import math
                import struct
                with Codec(16000, True) as enc:
                    tone = [int(12000 * math.sin(2.0 * math.pi * 440.0 * i / 16000.0)) for i in range(960)]
                    loud = struct.pack('<960h', *tone)
                    await ws.send(pack_frame(2, enc.encode(loud), 0))
                await asyncio.sleep(0.2)
                self.assertEqual(len(greetings), 1)
                await ws.close()
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_authorize_not_blocked_by_slow_control_telemetry(self):
        from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
        import threading

        gate = threading.Event()
        order = []

        class SlowHandler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_POST(self):
                length = int(self.headers.get('Content-Length', '0'))
                _ = self.rfile.read(length)
                if self.path.endswith('/transcript'):
                    order.append('transcript_start')
                    gate.wait(timeout=2.0)
                    order.append('transcript_end')
                elif self.path.endswith('/authorize'):
                    order.append('authorize')
                body = json.dumps({'ok': True, 'allowed': True}).encode()
                self.send_response(200)
                self.send_header('Content-Type', 'application/json')
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        httpd = ThreadingHTTPServer(('127.0.0.1', 0), SlowHandler)
        port = httpd.server_address[1]
        th = threading.Thread(target=httpd.serve_forever, daemon=True)
        th.start()
        try:
            cfg = Config(
                host='127.0.0.1', port=0, token='t', key='k', provider='mock',
                control_url=f'http://127.0.0.1:{port}', control_secret='s' * 32,
            )
            gw = Gateway(cfg)
            t_tx = asyncio.create_task(gw._control_post('/api/internal/voice-gateway/transcript', {'text': 'hi'}, timeout=3.0))
            await asyncio.sleep(0.1)
            t0 = time.monotonic()
            st, body = await gw._control_post('/api/internal/voice-gateway/authorize', {'device_id': 'deskbot-01'}, timeout=2.0)
            auth_ms = (time.monotonic() - t0) * 1000
            self.assertEqual(st, 200)
            self.assertTrue(body.get('allowed'))
            self.assertLess(auth_ms, 500.0)
            gate.set()
            await t_tx
            self.assertEqual(order[:2], ['transcript_start', 'authorize'])
        finally:
            gate.set()
            httpd.shutdown()
            httpd.server_close()

    async def test_warm_resume_rotates_auth_snapshot_sid_and_preserves_close_reason(self):
        # Simulate Worker voice_studio_sessions uniqueness: reusing the same session_id
        # after config_version bumps returns 409 snapshot_conflict.
        issued_rows = {}
        auth_sids = []
        applied_sids = []
        state = {'config_version': 1, 'greet': False, 'force_deny': None}

        async def control_fn(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                if state['force_deny'] is not None:
                    st, reason = state['force_deny']
                    return st, {'ok': False, 'allowed': False, 'reason': reason}
                sid = payload.get('session_id')
                auth_sids.append(sid)
                cv = state['config_version']
                if sid in issued_rows and issued_rows[sid] != cv:
                    return 409, {'ok': False, 'allowed': False, 'reason': 'snapshot_conflict'}
                issued_rows[sid] = cv
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                    'remaining_device_sec': 300, 'remaining_fleet_sec': 300,
                    'config': {
                        'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN',
                        'wake_greeting_enabled': state['greet'],
                    },
                    'snapshot': {
                        'schema_version': 1, 'snapshot_hash': f'{cv:064x}',
                        'revision': 2, 'ownership_epoch': 1,
                        'voice': 'Zephyr', 'model': 'gemini-live-1', 'language': 'vi-VN',
                        'dsp_profile': 'bypass',
                    },
                }
            if path == '/api/internal/voice-gateway/applied':
                applied_sids.append(payload.get('session_id'))
            return 200, {'ok': True}

        secret = 's' * 32
        cfg = Config(
            TOKEN, port=0, control_url='http://control.local', control_secret=secret,
            instant_connect=True, instant_connect_devices=frozenset({'deskbot-01'}),
            provider_idle_seconds=12, warm_standby_seconds=45,
        )
        tok = derive_device_token(secret, 'deskbot-01', 1)
        gw, srv, url = await self._start(cfg, factory=MockProvider, control_post=control_fn)
        try:
            async with connect(url, additional_headers={'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}) as ws:
                await ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2, 'preconnect': True,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                hello = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
                outer_sid = hello['session_id']
                self.assertEqual(auth_sids[0], outer_sid)

                # Bump config_version during warm standby; resume must mint a fresh 32-hex session_id.
                state['config_version'] = 2
                state['greet'] = True
                await ws.send(json.dumps({'session_id': outer_sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_rot_1'}))
                for _ in range(10):
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 3.0))
                    if msg.get('type') == 'session' and msg.get('state') == 'resumed' and msg.get('wake_greeting_enabled') is True:
                        break
                await asyncio.sleep(0.15)
                self.assertEqual(len(auth_sids), 2)
                self.assertNotEqual(auth_sids[1], outer_sid)
                self.assertEqual(len(auth_sids[1]), 32)
                self.assertIn(auth_sids[1], applied_sids)

                # Enter standby and force a 409 snapshot_conflict on next resume; close_reason must not be masked as ws_err_1006.
                await ws.send(json.dumps({'session_id': outer_sid, 'type': 'listen', 'state': 'standby'}))
                for _ in range(20):
                    raw = await asyncio.wait_for(ws.recv(), 2.0)
                    if isinstance(raw, str) and json.loads(raw).get('state') == 'standby':
                        break
                state['force_deny'] = (409, 'snapshot_conflict')
                await ws.send(json.dumps({'session_id': outer_sid, 'type': 'session', 'state': 'resume', 'wake_id': 'wk_rot_deny'}))
                try:
                    for _ in range(10):
                        await asyncio.wait_for(ws.recv(), 2.0)
                except ConnectionClosed as exc:
                    self.assertEqual(exc.rcvd.code if exc.rcvd else 0, 1013)
            await asyncio.sleep(0.05)
            self.assertEqual(gw.recent_metrics[-1]['reason'], 'snapshot_conflict')
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_device_allowlist_enforced_under_control_plane(self):
        from nemo_gateway.server import derive_device_token

        auth_calls = []
        providers_created = []

        async def control_fn(path, payload, timeout=4.0):
            auth_calls.append(path)
            return 200, {'ok': True, 'allowed': True, 'device_id': payload.get('device_id')}

        def make_provider(*args, **kwargs):
            providers_created.append(1)
            raise AssertionError('provider must not be created for disallowed device')

        secret = 's' * 32
        cfg = Config(
            host='127.0.0.1', port=0, token='unused', key='unused', provider='mock',
            control_url='http://127.0.0.1:9', control_secret=secret,
            device_allowlist=('deskbot-01',),
            instant_connect=True, instant_connect_devices=('deskbot-01',),
        )
        gw = Gateway(cfg, provider_factory=make_provider, control_client=control_fn)
        srv = await gw.serve()
        port = srv.sockets[0].getsockname()[1]
        url = f'ws://127.0.0.1:{port}/voice'
        tok_db04 = derive_device_token(secret, 'deskbot-04', 1)
        try:
            # 1. Explicit X-Nemo-Device-Id: deskbot-04 -> HTTP 403 before WS upgrade
            with self.assertRaises(Exception) as ctx1:
                async with connect(
                    url,
                    additional_headers={
                        'Authorization': f'Bearer {tok_db04}',
                        'X-Nemo-Device-Id': 'deskbot-04',
                        'Device-Id': '00:00:00:00:00:04',
                        'Client-Id': 'c4',
                        'Protocol-Version': '2',
                    },
                ):
                    pass
            self.assertIn('403', str(ctx1.exception))

            # 2. Omitted X-Nemo-Device-Id with valid HMAC token for deskbot-04 -> 1008 device_not_allowed
            async with connect(
                url,
                additional_headers={
                    'Authorization': f'Bearer {tok_db04}',
                    'Device-Id': '00:00:00:00:00:04',
                    'Client-Id': 'c4',
                    'Protocol-Version': '2',
                },
            ) as ws:
                with self.assertRaises(ConnectionClosed) as ctx2:
                    await asyncio.wait_for(ws.recv(), 2.0)
                self.assertEqual(ctx2.exception.rcvd.code if ctx2.exception.rcvd else 0, 1008)
                self.assertEqual(ctx2.exception.rcvd.reason if ctx2.exception.rcvd else '', 'device_not_allowed')

            self.assertEqual(auth_calls, [])
            self.assertEqual(providers_created, [])
            await asyncio.sleep(0.05)
            self.assertEqual(gw.recent_metrics[-1]['reason'], 'device_not_allowed')
        finally:
            srv.close()
            await srv.wait_closed()

    async def test_single_device_standby_deduplication_on_failover(self):
        from websockets.exceptions import ConnectionClosed

        secret = 's' * 32
        tok = derive_device_token(secret, 'deskbot-01', 1)
        usage_posts = []
        created = 0

        class CountingProvider(MockProvider):
            def __init__(self, *args, **kwargs):
                nonlocal created
                created += 1
                super().__init__(*args, **kwargs)

        async def control_post(path, payload, timeout=4.0):
            if path == '/api/internal/voice-gateway/authorize':
                return 200, {
                    'ok': True, 'allowed': True, 'device_id': 'deskbot-01',
                    'remaining_device_sec': 3600, 'remaining_fleet_sec': 3600,
                    'config': {'model': 'gemini-live-1', 'language': 'vi-VN', 'voice': '', 'preset': 'vi_general', 'idle_seconds': 20, 'max_seconds': 300},
                }
            if path == '/api/internal/voice-gateway/usage':
                usage_posts.append(payload)
            return 200, {'ok': True}

        cfg = Config(
            TOKEN, port=0, idle_seconds=20, max_seconds=300,
            provider_idle_seconds=2, warm_standby_seconds=15,
            instant_connect=True, instant_connect_devices=('deskbot-01',),
            heartbeat_seconds=5, max_concurrent_sessions=2, max_idle_connections=2,
            device_allowlist=('deskbot-01',),
            control_url='http://127.0.0.1:9', control_secret=secret,
        )
        gw, srv, url = await self._start(cfg, factory=CountingProvider, control_post=control_post)
        hdrs = {'Authorization': f'Bearer {tok}', 'X-Nemo-Device-Id': 'deskbot-01'}
        hello = json.dumps({
            'type': 'hello', 'version': 2, 'transport': 'websocket', 'preconnect': True,
            'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
        })
        try:
            async with connect(url, additional_headers=hdrs) as ws1:
                await ws1.send(hello)
                r1 = json.loads(await asyncio.wait_for(ws1.recv(), 2))
                self.assertEqual(r1['type'], 'hello')
                self.assertEqual(gw.idle_count, 1)
                # Simulate failover reconnect on a second socket while ws1 is still lingering in standby.
                async with connect(url, additional_headers=hdrs) as ws2:
                    await ws2.send(hello)
                    r2 = json.loads(await asyncio.wait_for(ws2.recv(), 2))
                    self.assertEqual(r2['type'], 'hello')
                    await asyncio.sleep(0.1)
                    # Only ONE idle standby socket may exist for deskbot-01; ws1 must be closed (1000 superseded).
                    self.assertEqual(gw.idle_count, 1)
                    with self.assertRaises(ConnectionClosed) as ctx:
                        await asyncio.wait_for(ws1.recv(), 2)
                    self.assertEqual(ctx.exception.code, 1000)
                    self.assertEqual(ctx.exception.reason, 'superseded')
            await asyncio.sleep(0.1)
            self.assertEqual(created, 0)
            self.assertEqual(usage_posts, [])
        finally:
            srv.close()
            await srv.wait_closed()


if __name__ == '__main__':
    unittest.main()
