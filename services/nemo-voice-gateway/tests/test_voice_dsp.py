import asyncio
import json
import math
import os
import random
import struct
import tempfile
import time
import unittest
import urllib.request
from pathlib import Path
from unittest.mock import patch

from websockets.asyncio.client import connect
from websockets.exceptions import ConnectionClosedError, InvalidStatus

from nemo_gateway.codec import Codec, pack_frame, unpack_frame
from nemo_gateway.providers import wrap_pcm16_wav
from nemo_gateway.server import Config, Gateway, derive_device_token
from nemo_gateway.voice_dsp import DspTurnFailed, PILOT_PERSONA, PROFILE, VoiceDsp, process_preview_wav

WORKER = os.getenv('NEMO_DSP_TEST_WORKER', '')
TOKEN = 'p1b-mock-device-token-123456789'
VOICE = 'Zephyr'
ID = 'dsp-test-01'
SECRET = 'p1b-control-test-secret-123456'


def tone(ms, frequency=203, gain=12000):
    return b''.join(
        struct.pack('<h', round(gain * math.sin(i * 2 * math.pi * frequency / 24000)))
        for i in range(ms * 24)
    )


def pcm_chunks(raw, seed):
    rng = random.Random(seed)
    position = 0
    while position < len(raw):
        size = 48 * rng.randint(10, 60)
        yield raw[position:position + size]
        position += size


async def render(dsp, raw, seed, generation=0):
    output = [await dsp.process(chunk, generation) for chunk in pcm_chunks(raw, seed)]
    output.append(await dsp.flush(generation))
    return b''.join(output)


class ScriptedProvider:
    def __init__(self, pcm, seed=1):
        self.pcm = pcm
        self.seed = seed
        self.queue = asyncio.Queue()

    async def start(self):
        pass

    async def close(self):
        pass

    async def audio(self, _):
        pass

    async def end(self):
        for chunk in pcm_chunks(self.pcm, self.seed):
            self.queue.put_nowait(('audio', chunk))
        self.queue.put_nowait(('done', None))
        self.seed += 1

    async def cancel_turn(self):
        while not self.queue.empty():
            self.queue.get_nowait()

    async def events(self):
        while True:
            yield await self.queue.get()


def config(worker, **kwargs):
    return Config(
        TOKEN, port=0, voice=VOICE, voice_persona=PILOT_PERSONA,
        device_allowlist=(ID,), dsp_devices=(ID,), dsp_worker=worker,
        tts_start_lead_ms=0, idle_seconds=20, **kwargs,
    )


def endpoint(server):
    return f'ws://127.0.0.1:{server.sockets[0].getsockname()[1]}/voice'


async def hello(ws, duration):
    await ws.send(json.dumps({
        'type': 'hello', 'version': 2, 'transport': 'websocket',
        'audio_params': {'format': 'opus', 'sample_rate': 16000,
                         'channels': 1, 'frame_duration': duration},
    }))
    response = json.loads(await asyncio.wait_for(ws.recv(), 2))
    if response['audio_params']['frame_duration'] != duration:
        raise AssertionError('Gateway negotiated the wrong frame size')
    return response['session_id']


async def event(ws, session, kind, **extra):
    await ws.send(json.dumps(dict(type=kind, session_id=session, **extra)))


async def packets(ws, interrupted=False):
    output = []
    async with asyncio.timeout(4):
        while True:
            message = await ws.recv()
            if isinstance(message, bytes):
                output.append(unpack_frame(2, message))
                continue
            value = json.loads(message)
            if value.get('state') == 'stop':
                if bool(value.get('interrupted')) != interrupted:
                    raise AssertionError('unexpected stop state')
                return output


class BypassTests(unittest.IsolatedAsyncioTestCase):
    async def test_bypass_and_missing_worker_are_bit_exact(self):
        raw = tone(163)
        for worker in ('', '/nonexistent/nemo-voice-dsp'):
            dsp = VoiceDsp(worker)
            try:
                self.assertEqual(await render(dsp, raw, 1), raw)
                self.assertEqual(dsp.failed, bool(worker))
            finally:
                await dsp.close()


@unittest.skipUnless(WORKER, 'set NEMO_DSP_TEST_WORKER to run native QA')
class NativeDspTests(unittest.IsolatedAsyncioTestCase):
    async def test_studio_preview_authentication_adjustments_and_native_only(self):
        raw = wrap_pcm16_wav(tone(457), 24000, 1)

        def no_provider():
            raise AssertionError('Studio preview must not open a provider session')

        gw = Gateway(config(WORKER, control_secret=SECRET), no_provider, preview_synth=no_provider)
        server = await gw.serve()
        url = endpoint(server).removesuffix('/voice') + '/internal/voice-dsp-preview'
        try:
            with self.assertRaises(InvalidStatus) as error:
                async with connect(url):
                    self.fail('private renderer accepted unauthenticated client')
            self.assertEqual(error.exception.response.status_code, 401)
            headers = {'X-Voice-Gateway-Secret': SECRET}
            async with connect(url, additional_headers=headers) as ws:
                await ws.send(json.dumps({'pitch': 2.4, 'formant': 1.05, 'wav_bytes': len(raw)}))
                for offset in range(0, len(raw), 8192):
                    await ws.send(raw[offset:offset + 8192])
                processed = await asyncio.wait_for(ws.recv(), 3)
            self.assertEqual(processed, await process_preview_wav(raw, WORKER, parameters=(2.4, 1.05), strict=True))
            self.assertNotEqual(processed, raw)
            self.assertNotEqual(processed, await process_preview_wav(raw, WORKER))
            async with connect(url, additional_headers=headers) as ws:
                await ws.send(json.dumps({'pitch': 9, 'formant': 1.05}))
                with self.assertRaises(ConnectionClosedError):
                    await asyncio.wait_for(ws.recv(), 2)
        finally:
            server.close()
            await server.wait_closed()

    async def test_studio_snapshot_fixed_until_reconnect_and_ack_matches_applied_profile(self):
        raw = tone(226)
        snapshot = {'schema_version': 1, 'snapshot_hash': 'a' * 64, 'revision': 7,
                    'ownership_epoch': 2, 'dsp_profile': PROFILE, 'voice': VOICE,
                    'model': 'gemini-live-1', 'language': 'vi-VN', 'voice_persona': PILOT_PERSONA}
        authorizations = []
        acks = asyncio.Queue()

        async def control(path, payload, timeout):
            if path.endswith('/authorize'):
                self.assertEqual(payload['snapshot_version'], 1)
                authorizations.append(payload['session_id'])
                return 200, {'allowed': True, 'device_id': ID, 'require_fresh_snapshot': True,
                             'snapshot': dict(snapshot), 'config': {'voice': 'legacy-default'}}
            if path.endswith('/applied'):
                acks.put_nowait(payload)
            return 200, {}

        gw = Gateway(config(WORKER, control_url='https://fake.invalid', control_secret=SECRET,
                            max_concurrent_sessions=2),
                     lambda: ScriptedProvider(raw), control_client=control)
        server = await gw.serve()
        headers = {'Authorization': 'Bearer ' + derive_device_token(SECRET, ID, 1)}
        try:
            async with connect(endpoint(server), additional_headers=headers) as ws:
                session = await hello(ws, 20)
                await event(ws, session, 'listen', state='stop')
                self.assertEqual(await asyncio.wait_for(acks.get(), 3), {
                    'device_id': ID, 'session_id': session, 'snapshot_hash': 'a' * 64,
                    'revision': 7, 'ownership_epoch': 2, 'actual_dsp': PROFILE, 'status': 'applied',
                })
                first = await packets(ws)
                snapshot.update(snapshot_hash='b' * 64, revision=8, dsp_profile='bypass', voice='Sadachbia')
                await event(ws, session, 'listen', state='stop')
                self.assertEqual(len(await packets(ws)), len(first))
                self.assertEqual(authorizations, [session])
                self.assertTrue(acks.empty())
            async with connect(endpoint(server), additional_headers=headers) as ws:
                next_session = await hello(ws, 20)
                await event(ws, next_session, 'listen', state='stop')
                self.assertEqual(await asyncio.wait_for(acks.get(), 3), {
                    'device_id': ID, 'session_id': next_session, 'snapshot_hash': 'b' * 64,
                    'revision': 8, 'ownership_epoch': 2, 'actual_dsp': 'bypass', 'status': 'applied',
                })
                bypass = await packets(ws)
            self.assertEqual(authorizations, [session, next_session])
            self.assertNotEqual(first, bypass)
            with Codec(24000, True) as encoder:
                self.assertEqual(bypass, [encoder.encode(raw[i:i+960].ljust(960, b'\x00')) for i in range(0, len(raw), 960)])
        finally:
            server.close()
            await server.wait_closed()

    async def test_stream_flush_reset_and_preview(self):
        raw = tone(591)
        dsp = VoiceDsp(WORKER)
        try:
            out = await render(dsp, raw, 4)
            self.assertEqual(len(out), len(raw))
            self.assertNotEqual(out, raw)
            self.assertEqual(await dsp.flush(0), b'')
            self.assertLessEqual(max(abs(x) for x, in struct.iter_unpack('<h', out)), 29204)
            self.assertEqual(len(await render(dsp, tone(13), 1, 1)), len(tone(13)))
            # An interrupted input must not leave a tail on a subsequent silent turn.
            await dsp.process(tone(30), 2)
            after = await render(dsp, bytes(4800), 2, 3)
            self.assertEqual(after, bytes(4800))
        finally:
            await dsp.close()
        ref = wrap_pcm16_wav(raw, 24000, 1)
        preview = await process_preview_wav(ref, WORKER)
        one = VoiceDsp(WORKER)
        try:
            streamed = b''.join(
                [await one.process(raw[i:i+960], 0) for i in range(0, len(raw), 960)]
                + [await one.flush(0)]
            )
        finally:
            await one.close()
        self.assertEqual(preview, wrap_pcm16_wav(streamed, 24000, 1))

    async def test_limiter_stays_below_full_scale(self):
        dsp = VoiceDsp(WORKER)
        try:
            output = await render(dsp, tone(390, gain=32767), 1)
            self.assertGreater(dsp.limited_samples, 0)
            self.assertLessEqual(max(abs(x) for x, in struct.iter_unpack('<h', output)), 29204)
        finally:
            await dsp.close()

    async def test_odd_byte_boundary_and_worker_exit(self):
        early = VoiceDsp(WORKER)
        later = VoiceDsp(WORKER)
        try:
            a, b = tone(15), tone(70)
            self.assertEqual(await early.process(a[:1], 0), b'')
            self.assertEqual(await early.process(a[1:], 0), b'')
            early._proc.kill()
            await early._proc.wait()
            self.assertEqual(await early.process(b, 0), a + b)
            self.assertEqual(await early.flush(0), b'')
            self.assertTrue(await later.process(b, 0))
            later._proc.kill()
            await later._proc.wait()
            with self.assertRaises(DspTurnFailed):
                await later.process(a, 0)
            self.assertEqual(await later.process(a, 1), a)
        finally:
            await early.close()
            await later.close()

    async def test_flag_bypass_opus_and_device_preview(self):
        raw = tone(185)
        raw_wav = wrap_pcm16_wav(raw, 24000, 1)
        source_calls = []

        async def synth(voice, language):
            source_calls.append((voice, language))
            return raw_wav

        async def authorize(path, payload, timeout):
            return 200, {'allowed': True, 'device_id': ID, 'require_fresh_snapshot': True,
                         'config': {'voice': VOICE, 'voice_persona': PILOT_PERSONA, 'language': 'vi-VN'}}

        with tempfile.TemporaryDirectory() as cache, patch('nemo_gateway.server._PREVIEW_CACHE_DIR', cache):
            gw = Gateway(config(WORKER, control_secret=SECRET), lambda: ScriptedProvider(raw), preview_synth=synth)
            server = await gw.serve()
            try:
                def fetch(device):
                    req = urllib.request.Request(
                        endpoint(server).replace('ws:', 'http:').replace('/voice', '/internal/preview-voice')
                        + '?voice=Zephyr&language=vi-VN',
                        headers={'X-Voice-Gateway-Secret': SECRET, 'X-Nemo-Voice-Persona': PILOT_PERSONA,
                                 'X-Nemo-DSP-Device': device},
                    )
                    with urllib.request.urlopen(req, timeout=3) as response:
                        return response.read(), response.headers['Cache-Control']

                raw_again, _ = await asyncio.to_thread(fetch, 'different-device')
                changed, cache_policy = await asyncio.to_thread(fetch, ID)
                self.assertEqual(raw_again, raw_wav)
                self.assertEqual(changed, await process_preview_wav(raw_wav, WORKER))
                self.assertEqual(cache_policy, 'private, no-store')
                self.assertEqual(source_calls, [(VOICE, 'vi-VN')])
            finally:
                server.close()
                await server.wait_closed()

        gw = Gateway(
            Config('', port=0, control_url='https://fake.invalid', control_secret=SECRET,
                   dsp_worker=WORKER, dsp_devices=('flagged-other-device',), tts_start_lead_ms=0),
            lambda: ScriptedProvider(raw), control_client=authorize,
        )
        server = await gw.serve()
        try:
            headers = {'Authorization': 'Bearer ' + derive_device_token(SECRET, ID, 1)}
            async with connect(endpoint(server), additional_headers=headers) as ws:
                session = await hello(ws, 60)
                await event(ws, session, 'listen', state='stop')
                wire = await packets(ws)
            with Codec(24000, True) as encoder:
                expected = [
                    encoder.encode(raw[i:i+2880].ljust(2880, b'\x00'))
                    for i in range(0, len(raw), 2880)
                ]
            self.assertEqual(wire, expected)
        finally:
            server.close()
            await server.wait_closed()

    async def test_100_mock_turns_stress_and_20_barge_ins(self):
        raw = tone(226)
        for sessions, turns_per_session in ((1, 10), (5, 6), (10, 6)):
            gw = Gateway(config(WORKER, max_concurrent_sessions=sessions), lambda: ScriptedProvider(raw))
            server = await gw.serve()
            async def conversation(index):
                duration = (20, 40, 60)[index % 3]
                async with connect(endpoint(server), additional_headers={
                    'Authorization': 'Bearer ' + TOKEN, 'X-Nemo-Device-Id': ID,
                }) as ws:
                    session = await hello(ws, duration)
                    for _ in range(turns_per_session):
                        await event(ws, session, 'listen', state='stop')
                        out = await packets(ws)
                        expected = (226 + duration - 1) // duration
                        self.assertEqual(len(out), expected)
                        with Codec(24000, False) as decoder:
                            self.assertEqual(
                                len(b''.join(decoder.decode(packet) for packet in out)),
                                expected * duration * 48,
                            )

            try:
                await asyncio.gather(*(conversation(i) for i in range(sessions)))
                print(f'gateway_stress sessions={sessions} turns={sessions * turns_per_session}', flush=True)
            finally:
                server.close()
                await server.wait_closed()

        gw = Gateway(config(WORKER, pacing_burst_frames=1), lambda: ScriptedProvider(tone(730)))
        server = await gw.serve()
        abort_times = []
        try:
            async with connect(endpoint(server), additional_headers={
                'Authorization': 'Bearer ' + TOKEN, 'X-Nemo-Device-Id': ID,
            }) as ws:
                session = await hello(ws, 40)
                for _ in range(20):
                    await event(ws, session, 'listen', state='stop')
                    async with asyncio.timeout(3):
                        while not isinstance(await ws.recv(), bytes):
                            continue
                    started = time.monotonic()
                    await event(ws, session, 'abort')
                    await packets(ws, interrupted=True)
                    abort_times.append(1000 * (time.monotonic() - started))
                    with self.assertRaises(TimeoutError):
                        await asyncio.wait_for(ws.recv(), 0.075)
                # A natural turn after repeated aborts must carry a full flush.
                await event(ws, session, 'listen', state='stop')
                self.assertEqual(len(await packets(ws)), 19)
            elapsed = sorted(abort_times)[18]
            self.assertLess(elapsed, 250.0)
            print(f'gateway_barge_in clean=20/20 mock_stop_p95_ms={elapsed:.3f}', flush=True)
        finally:
            server.close()
            await server.wait_closed()

    async def test_native_exit_aborts_current_turn_and_next_turn_bypasses(self):
        raw = tone(310)
        original = VoiceDsp._exchange
        started_audio = asyncio.Event()
        crashed = False
        replies = 0

        async def crash_after_first_frame(dsp, command, payload=b''):
            nonlocal crashed, replies
            if payload:
                replies += 1
            if dsp._emitted and replies >= 5 and payload and not crashed:
                await started_audio.wait()
                crashed = True
                dsp._proc.kill()
                await dsp._proc.wait()
            return await original(dsp, command, payload)

        with patch.object(VoiceDsp, '_exchange', crash_after_first_frame):
            gw = Gateway(config(WORKER), lambda: ScriptedProvider(raw))
            server = await gw.serve()
            try:
                headers = {'Authorization': 'Bearer ' + TOKEN, 'X-Nemo-Device-Id': ID}
                async with connect(endpoint(server), additional_headers=headers) as ws:
                    session = await hello(ws, 20)
                    await event(ws, session, 'listen', state='stop')
                    async with asyncio.timeout(3):
                        while not isinstance(await ws.recv(), bytes):
                            continue
                    started_audio.set()
                    await packets(ws, interrupted=True)
                    await event(ws, session, 'listen', state='stop')
                    self.assertEqual(len(await packets(ws)), 16)
                    self.assertTrue(crashed)
                # Reconnecting gets a new worker. A former generation cannot emit on this socket.
                async with connect(endpoint(server), additional_headers=headers) as ws:
                    session = await hello(ws, 20)
                    with self.assertRaises(TimeoutError):
                        await asyncio.wait_for(ws.recv(), 0.075)
                    await event(ws, session, 'listen', state='stop')
                    self.assertEqual(len(await packets(ws)), 16)
            finally:
                server.close()
                await server.wait_closed()

    async def test_abort_during_inflight_flush_drops_tail(self):
        flush_entered = asyncio.Event()
        real_flush = VoiceDsp.flush
        delayed = True

        async def gated_flush(dsp, generation):
            nonlocal delayed
            if delayed:
                delayed = False
                flush_entered.set()
                await asyncio.sleep(2)
            return await real_flush(dsp, generation)

        with patch.object(VoiceDsp, 'flush', gated_flush):
            gw = Gateway(config(WORKER, pacing_burst_frames=1), lambda: ScriptedProvider(tone(410)))
            server = await gw.serve()
            try:
                async with connect(endpoint(server), additional_headers={
                    'Authorization': 'Bearer ' + TOKEN, 'X-Nemo-Device-Id': ID,
                }) as ws:
                    session = await hello(ws, 40)
                    await event(ws, session, 'listen', state='stop')
                    await asyncio.wait_for(flush_entered.wait(), 2)
                    async with asyncio.timeout(3):
                        while not isinstance(await ws.recv(), bytes):
                            continue
                    await event(ws, session, 'abort')
                    await packets(ws, interrupted=True)
                    with self.assertRaises(TimeoutError):
                        await asyncio.wait_for(ws.recv(), 0.09)
                    await event(ws, session, 'listen', state='stop')
                    self.assertEqual(len(await packets(ws)), 11)
            finally:
                server.close()
                await server.wait_closed()
