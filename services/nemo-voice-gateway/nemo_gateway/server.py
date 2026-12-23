"""Hardened local-first Nemo Voice Gateway pilot (paced downlink, pre-roll, in-session barge-in)."""
import asyncio
import hmac
import json
import logging
import os
import time
import uuid
from collections import deque
from dataclasses import dataclass
from http import HTTPStatus
from websockets.asyncio.server import serve
from websockets.exceptions import ConnectionClosed
from .codec import Codec, pack_frame, unpack_frame
from .providers import MockProvider, GeminiProvider

log = logging.getLogger('nemo')

_LOOPBACK_HOSTS = {'127.0.0.1', '::1', 'localhost'}
_SENTENCE_BREAKS = frozenset('.?!。？！\n')
_NEGOTIATED_DURATIONS = (20, 40, 60)


def _env_bool(name, default):
    raw = os.getenv(name)
    if raw is None or raw == '':
        return default
    return raw.strip().lower() in ('1', 'true', 'yes', 'on')


@dataclass(frozen=True)
class Config:
    token: str
    provider: str = 'mock'
    key: str = ''
    model: str = 'gemini-live-1'
    voice: str = ''
    host: str = '127.0.0.1'
    port: int = 8080
    max_seconds: int = 300
    idle_seconds: int = 20
    language: str = 'vi-VN'
    device_allowlist: tuple[str, ...] = ()
    pacing_enabled: bool = True
    pacing_burst_frames: int = 8
    tts_start_lead_ms: int = 120
    preroll_max_frames: int = 30
    abort_closes_session: bool = False
    mock_auto_trigger_frames: int = 15

    @classmethod
    def env(cls):
        raw_allow = os.environ.get('NEMO_DEVICE_ALLOWLIST', '')
        allowlist = tuple(item.strip() for item in raw_allow.split(',') if item.strip())
        cfg = cls(
            token=os.environ.get('NEMO_TOKEN', ''),
            provider=os.environ.get('NEMO_PROVIDER', 'mock'),
            key=os.environ.get('GEMINI_API_KEY', ''),
            model=os.environ.get('NEMO_GEMINI_MODEL', 'gemini-live-1').strip() or 'gemini-live-1',
            voice=os.environ.get('NEMO_GEMINI_VOICE', '').strip(),
            host=os.environ.get('NEMO_HOST', '127.0.0.1').strip() or '127.0.0.1',
            port=int(os.environ.get('NEMO_PORT', '8080')),
            max_seconds=int(os.environ.get('NEMO_MAX_SECONDS', '300')),
            idle_seconds=int(os.environ.get('NEMO_IDLE_SECONDS', '20')),
            language=os.environ.get('NEMO_LANGUAGE', 'vi-VN'),
            device_allowlist=allowlist,
            pacing_enabled=_env_bool('NEMO_PACING', True),
            pacing_burst_frames=int(os.environ.get('NEMO_PACING_BURST_FRAMES', '8')),
            tts_start_lead_ms=int(os.environ.get('NEMO_TTS_START_LEAD_MS', '120')),
            preroll_max_frames=int(os.environ.get('NEMO_PREROLL_MAX_FRAMES', '30')),
            abort_closes_session=_env_bool('NEMO_ABORT_CLOSES_SESSION', False),
            mock_auto_trigger_frames=int(os.environ.get('NEMO_MOCK_AUTO_TRIGGER_FRAMES', '15')),
        )
        if len(cfg.token) < 24:
            raise SystemExit('Generate a random NEMO_TOKEN of at least 24 characters')
        if cfg.provider not in ('mock', 'gemini'):
            raise SystemExit('NEMO_PROVIDER must be mock or gemini')
        if cfg.provider == 'gemini' and (not cfg.key or os.getenv('NEMO_LIVE_CONFIRM') != 'YES'):
            raise SystemExit('Live mode requires GEMINI_API_KEY and explicit NEMO_LIVE_CONFIRM=YES')
        if not 10 <= cfg.max_seconds <= 300 or not 5 <= cfg.idle_seconds <= 60:
            raise SystemExit('Pilot session/idle limits exceed allowed range')
        if not 1 <= cfg.pacing_burst_frames <= 12:
            raise SystemExit('NEMO_PACING_BURST_FRAMES must be 1..12')
        if not 0 <= cfg.tts_start_lead_ms <= 250:
            raise SystemExit('NEMO_TTS_START_LEAD_MS must be 0..250')
        if not 1 <= cfg.preroll_max_frames <= 40:
            raise SystemExit('NEMO_PREROLL_MAX_FRAMES must be 1..40')
        if not 1 <= cfg.mock_auto_trigger_frames <= 200:
            raise SystemExit('NEMO_MOCK_AUTO_TRIGGER_FRAMES must be 1..200')
        return cfg


def _drain_queue(q):
    while not q.empty():
        try:
            q.get_nowait()
        except asyncio.QueueEmpty:
            break


def _extract_ready_sentences(tx_fragments, force=False):
    """Pop complete sentences (>=1) or long chunks (>=48 chars) for incremental subtitles."""
    if not tx_fragments:
        return []
    combined = ''.join(tx_fragments)
    if len(combined) > 8192:
        combined = combined[-8192:]
    out = []
    if force:
        text = combined.strip()
        tx_fragments.clear()
        if text:
            out.append(text[:8192])
        return out

    start = 0
    for idx, ch in enumerate(combined):
        if ch in _SENTENCE_BREAKS:
            chunk = combined[start:idx + 1].strip()
            if chunk:
                out.append(chunk[:1024])
            start = idx + 1
    rem = combined[start:]
    if len(rem) >= 48:
        cut = rem.rfind(' ')
        if cut < 16:
            cut = len(rem)
        chunk = rem[:cut].strip()
        if chunk:
            out.append(chunk[:1024])
        rem = rem[cut:].lstrip()
    tx_fragments.clear()
    if rem:
        tx_fragments.append(rem[:8192])
    return out


class Gateway:
    def __init__(self, cfg, provider_factory=None):
        self.cfg = cfg
        self.active = False
        self.factory = provider_factory or self._default_factory

    def _default_factory(self):
        if self.cfg.provider == 'gemini':
            return GeminiProvider(
                self.cfg.key,
                model=self.cfg.model,
                language=self.cfg.language,
                voice=self.cfg.voice,
            )
        return MockProvider(auto_trigger_frames=self.cfg.mock_auto_trigger_frames)

    def check_request(self, conn, request):
        path = request.path.split('?', 1)[0]
        if path == '/healthz':
            return conn.respond(HTTPStatus.OK, 'ok\n')
        if path != '/voice':
            return conn.respond(HTTPStatus.NOT_FOUND, 'not found\n')
        if not hmac.compare_digest(request.headers.get('Authorization', ''), 'Bearer ' + self.cfg.token):
            return conn.respond(HTTPStatus.UNAUTHORIZED, 'unauthorized\n')
        if self.cfg.device_allowlist:
            logical_id = request.headers.get('X-Nemo-Device-Id', '').strip()
            hw_id = request.headers.get('Device-Id', '').strip()
            if logical_id not in self.cfg.device_allowlist and hw_id not in self.cfg.device_allowlist:
                return conn.respond(HTTPStatus.FORBIDDEN, 'device not allowed\n')
        if self.active:
            return conn.respond(HTTPStatus.SERVICE_UNAVAILABLE, 'pilot busy\n')

    async def handler(self, ws):
        if self.active:
            await ws.close(1013, 'pilot busy')
            return
        self.active = True
        session_id = uuid.uuid4().hex
        started = time.monotonic()
        last_activity = started
        counters = {
            'input_bytes': 0,
            'input_frames': 0,
            'output_bytes': 0,
            'output_frames': 0,
            'preroll_dropped': 0,
            'downlink_queue_peak': 0,
            'downlink_underruns': 0,
            'barge_in_count': 0,
            'setup_ms': None,
        }
        provider = None
        provider_task = None
        reader_task = None
        upstream_task = None
        downlink_task = None
        provider_ready = asyncio.Event()
        provider_error = None

        try:
            async with asyncio.timeout(self.cfg.max_seconds):
                hello = json.loads(await asyncio.wait_for(ws.recv(), 5))
                version = hello.get('version')
                ap = hello.get('audio_params', {})
                if (
                    hello.get('type') != 'hello'
                    or hello.get('transport') != 'websocket'
                    or type(version) is not int
                    or version not in (1, 2, 3)
                    or ap.get('format') != 'opus'
                    or ap.get('sample_rate') != 16000
                    or ap.get('channels') != 1
                ):
                    await ws.close(1008, 'unsupported hello')
                    return

                requested_dur = ap.get('frame_duration', 60)
                duration = requested_dur if requested_dur in _NEGOTIATED_DURATIONS else 60
                frame_bytes = 24000 * duration // 1000 * 2
                speaking = False
                active_generation = 0
                listen_mode = 'auto'
                timestamp = 0
                pcm_buffer = bytearray()
                tx_fragments = []
                pending_sentences = deque()
                preroll = deque()
                pending_end = False
                upstream_queue = asyncio.Queue(maxsize=16)
                downlink_queue = asyncio.Queue(maxsize=160)
                cancel_event = asyncio.Event()
                send_lock = asyncio.Lock()

                async def send_json(typ, **kw):
                    async with send_lock:
                        await ws.send(json.dumps(dict(type=typ, session_id=session_id, **kw), ensure_ascii=False))

                async def send_binary(frame):
                    async with send_lock:
                        await ws.send(frame)

                await send_json(
                    'hello',
                    transport='websocket',
                    version=version,
                    audio_params={
                        'format': 'opus',
                        'sample_rate': 24000,
                        'channels': 1,
                        'frame_duration': duration,
                    },
                )

                def enqueue_downlink(item):
                    nonlocal counters
                    if downlink_queue.full():
                        try:
                            downlink_queue.get_nowait()
                        except asyncio.QueueEmpty:
                            pass
                    downlink_queue.put_nowait(item)
                    qsize = downlink_queue.qsize()
                    if qsize > counters['downlink_queue_peak']:
                        counters['downlink_queue_peak'] = qsize

                async def wait_interruptible(delay_s, gen):
                    if delay_s <= 0:
                        return gen == active_generation
                    if gen != active_generation:
                        return False
                    cancel_event.clear()
                    try:
                        await asyncio.wait_for(cancel_event.wait(), timeout=delay_s)
                        return False
                    except TimeoutError:
                        return gen == active_generation

                async def clear_turn_output(emit_stop=True, interrupted=False):
                    nonlocal active_generation, speaking
                    active_generation += 1
                    cancel_event.set()
                    pcm_buffer.clear()
                    tx_fragments.clear()
                    pending_sentences.clear()
                    _drain_queue(downlink_queue)
                    if emit_stop and speaking:
                        speaking = False
                        if interrupted:
                            await send_json('tts', state='stop', interrupted=True)
                        else:
                            await send_json('tts', state='stop')

                async def close_provider_instance(prov):
                    if prov is not None:
                        try:
                            await asyncio.wait_for(prov.close(), 3)
                        except Exception:
                            log.warning('provider close failed')

                async def stop_provider_tasks(cancel_upstream_queue=True):
                    nonlocal provider_task, reader_task, provider_error
                    tasks = [t for t in (provider_task, reader_task) if t is not None]
                    provider_task = None
                    reader_task = None
                    for t in tasks:
                        t.cancel()
                    if tasks:
                        await asyncio.gather(*tasks, return_exceptions=True)
                    provider_ready.clear()
                    provider_error = None
                    if cancel_upstream_queue:
                        preroll.clear()
                        _drain_queue(upstream_queue)

                async def run_reader(prov, turn_gen):
                    nonlocal last_activity, active_generation, speaking
                    async for kind, value in prov.events():
                        if turn_gen != active_generation:
                            if kind == 'usage':
                                log.info(
                                    'usage session=%s input=%s output=%s',
                                    session_id,
                                    value.get('promptTokenCount'),
                                    value.get('responseTokenCount'),
                                )
                            continue
                        last_activity = time.monotonic()
                        if kind == 'audio':
                            pcm_buffer.extend(value)
                            while len(pcm_buffer) >= frame_bytes:
                                chunk = bytes(pcm_buffer[:frame_bytes])
                                del pcm_buffer[:frame_bytes]
                                pkt = encoder.encode(chunk)
                                enqueue_downlink((turn_gen, 'audio', pkt))
                        elif kind == 'text':
                            tx_fragments.append(value[:1024])
                            if sum(map(len, tx_fragments)) > 8192:
                                tx_fragments.clear()
                            for sentence in _extract_ready_sentences(tx_fragments, force=False):
                                enqueue_downlink((turn_gen, 'sentence', sentence))
                        elif kind == 'stt':
                            await send_json('stt', text=value[:1024])
                        elif kind == 'interrupted':
                            counters['barge_in_count'] += 1
                            await clear_turn_output(emit_stop=True, interrupted=True)
                            turn_gen = active_generation
                        elif kind == 'done':
                            if pcm_buffer:
                                if len(pcm_buffer) % 2:
                                    raise ValueError('odd final PCM sample')
                                chunk = bytes(pcm_buffer).ljust(frame_bytes, b'\x00')
                                pcm_buffer.clear()
                                pkt = encoder.encode(chunk)
                                enqueue_downlink((turn_gen, 'audio', pkt))
                            for sentence in _extract_ready_sentences(tx_fragments, force=True):
                                enqueue_downlink((turn_gen, 'sentence', sentence))
                            enqueue_downlink((turn_gen, 'done', None))
                        elif kind == 'usage':
                            # Metrics only, never text/audio/credentials.
                            log.info(
                                'usage session=%s input=%s output=%s',
                                session_id,
                                value.get('promptTokenCount'),
                                value.get('responseTokenCount'),
                            )

                async def start_provider_bg(mode_snapshot, start_gen):
                    nonlocal provider, reader_task, provider_error
                    t0 = time.monotonic()
                    try:
                        prov = self.factory()
                        if hasattr(prov, 'set_listen_mode'):
                            prov.set_listen_mode(mode_snapshot)
                        await prov.start()
                        if start_gen != active_generation:
                            await close_provider_instance(prov)
                            return
                        provider = prov
                        counters['setup_ms'] = round((time.monotonic() - t0) * 1000, 1)
                        reader_task = asyncio.create_task(run_reader(prov, start_gen))
                        provider_ready.set()
                    except asyncio.CancelledError:
                        raise
                    except Exception as exc:
                        provider_error = exc
                        provider_ready.set()

                def ensure_provider_starting():
                    nonlocal provider_task
                    if provider is None and provider_task is None:
                        provider_ready.clear()
                        provider_task = asyncio.create_task(
                            start_provider_bg(listen_mode, active_generation)
                        )

                async def upstream_sender():
                    nonlocal pending_end
                    while True:
                        item = await upstream_queue.get()
                        kind, payload = item
                        if not provider_ready.is_set():
                            await provider_ready.wait()
                        if provider_error is not None:
                            raise provider_error
                        if provider is None:
                            continue
                        while preroll:
                            await provider.audio(preroll.popleft())
                        if kind == 'ensure':
                            if pending_end:
                                pending_end = False
                                await provider.end()
                            continue
                        if kind == 'audio':
                            await provider.audio(payload)
                        elif kind == 'end':
                            pending_end = False
                            await provider.end()

                async def flush_preroll_if_ready():
                    nonlocal pending_end
                    if not provider_ready.is_set() or provider_error is not None or provider is None:
                        return
                    while preroll:
                        pcm_chunk = preroll.popleft()
                        await upstream_queue.put(('audio', pcm_chunk))
                    if pending_end:
                        pending_end = False
                        await upstream_queue.put(('end', None))

                async def downlink_sender():
                    nonlocal speaking, timestamp, last_activity
                    next_send = None
                    last_sent_at = None
                    frame_s = duration / 1000.0
                    burst_s = max(1, self.cfg.pacing_burst_frames) * frame_s
                    lead_s = self.cfg.tts_start_lead_ms / 1000.0
                    underrun_gap_s = max(0.15, 2.5 * frame_s)
                    while True:
                        gen, kind, payload = await downlink_queue.get()
                        if gen != active_generation:
                            continue
                        if kind == 'audio':
                            if not speaking:
                                await send_json('tts', state='start')
                                speaking = True
                                last_activity = time.monotonic()
                                while pending_sentences and gen == active_generation:
                                    await send_json('tts', state='sentence_start', text=pending_sentences.popleft())
                                if not await wait_interruptible(lead_s, gen):
                                    continue
                                now = time.monotonic()
                                next_send = now - (burst_s - frame_s)
                                last_sent_at = None
                            if self.cfg.pacing_enabled:
                                now = time.monotonic()
                                if last_sent_at is not None and (now - last_sent_at) > underrun_gap_s:
                                    counters['downlink_underruns'] += 1
                                # Bounded token bucket: refill up to burst_s without unbounded catch-up bursts.
                                floor = now - (burst_s - frame_s)
                                if next_send is None or next_send < floor:
                                    next_send = floor
                                delay = next_send - now
                                if delay > 0 and not await wait_interruptible(delay, gen):
                                    continue
                            if gen != active_generation:
                                continue
                            await send_binary(pack_frame(version, payload, timestamp))
                            timestamp += duration
                            sent_at = time.monotonic()
                            last_sent_at = sent_at
                            last_activity = sent_at
                            if self.cfg.pacing_enabled:
                                next_send = (next_send if next_send is not None else sent_at) + frame_s
                            counters['output_bytes'] += frame_bytes
                            counters['output_frames'] += 1
                        elif kind == 'sentence':
                            if speaking:
                                await send_json('tts', state='sentence_start', text=payload)
                            else:
                                pending_sentences.append(payload)
                        elif kind == 'done':
                            while pending_sentences and speaking and gen == active_generation:
                                await send_json('tts', state='sentence_start', text=pending_sentences.popleft())
                            if speaking and gen == active_generation:
                                speaking = False
                                next_send = None
                                last_sent_at = None
                                last_activity = time.monotonic()
                                await send_json('tts', state='stop')

                with Codec(16000, False) as decoder, Codec(24000, True) as encoder:
                    upstream_task = asyncio.create_task(upstream_sender())
                    downlink_task = asyncio.create_task(downlink_sender())

                    while True:
                        for bg in (reader_task, upstream_task, downlink_task):
                            if bg is not None and bg.done():
                                bg.result()
                        if provider_error is not None:
                            raise provider_error
                        if (
                            not speaking
                            and downlink_queue.empty()
                            and time.monotonic() - last_activity > self.cfg.idle_seconds
                        ):
                            log.info(
                                'session=%s idle timeout after %.1fs without dialogue',
                                session_id,
                                time.monotonic() - last_activity,
                            )
                            await ws.close(1000, 'idle timeout')
                            break
                        try:
                            event = await asyncio.wait_for(ws.recv(), 0.25)
                        except TimeoutError:
                            continue
                        if isinstance(event, bytes):
                            pcm = decoder.decode(unpack_frame(version, event))
                            counters['input_bytes'] += len(pcm)
                            counters['input_frames'] += 1
                            ensure_provider_starting()
                            if not provider_ready.is_set():
                                if len(preroll) >= self.cfg.preroll_max_frames:
                                    preroll.popleft()
                                    counters['preroll_dropped'] += 1
                                preroll.append(pcm)
                                if upstream_queue.empty():
                                    upstream_queue.put_nowait(('ensure', None))
                            else:
                                if provider_error is not None:
                                    raise provider_error
                                await flush_preroll_if_ready()
                                await upstream_queue.put(('audio', pcm))
                        else:
                            msg = json.loads(event)
                            if msg.get('session_id', session_id) != session_id:
                                raise ValueError('wrong session')
                            typ, state = msg.get('type'), msg.get('state')
                            if typ in ('listen', 'abort'):
                                last_activity = time.monotonic()
                            if typ == 'listen' and state == 'start':
                                listen_mode = msg.get('mode', listen_mode)
                                if provider is not None and hasattr(provider, 'set_listen_mode'):
                                    provider.set_listen_mode(listen_mode)
                                ensure_provider_starting()
                            elif typ == 'listen' and state == 'stop':
                                if provider_ready.is_set() and provider is not None:
                                    await flush_preroll_if_ready()
                                    await upstream_queue.put(('end', None))
                                elif provider_task is not None:
                                    pending_end = True
                                    if upstream_queue.empty():
                                        upstream_queue.put_nowait(('ensure', None))
                            elif typ == 'abort':
                                counters['barge_in_count'] += 1
                                if self.cfg.abort_closes_session:
                                    await clear_turn_output(emit_stop=True, interrupted=True)
                                    await ws.close(1000, 'cancelled')
                                    break
                                # In-session barge-in keeps the device WebSocket open for DB-001.
                                await clear_turn_output(emit_stop=True, interrupted=True)
                                pending_end = False
                                preroll.clear()
                                _drain_queue(upstream_queue)
                                if provider is not None:
                                    if getattr(provider, 'recreate_on_cancel', False):
                                        old_prov = provider
                                        provider = None
                                        await stop_provider_tasks(cancel_upstream_queue=True)
                                        await close_provider_instance(old_prov)
                                        # Pre-warm next upstream session immediately after barge-in.
                                        ensure_provider_starting()
                                    else:
                                        if hasattr(provider, 'cancel_turn'):
                                            await provider.cancel_turn()
                                        if reader_task is not None:
                                            reader_task.cancel()
                                            await asyncio.gather(reader_task, return_exceptions=True)
                                            reader_task = asyncio.create_task(
                                                run_reader(provider, active_generation)
                                            )
                                elif provider_task is not None:
                                    await stop_provider_tasks(cancel_upstream_queue=True)
                            # listen.detect is a hint; MCP stays disabled in pilot.
        except TimeoutError:
            await ws.close(1000, 'pilot time limit')
        except (ConnectionClosed, asyncio.CancelledError):
            pass
        except Exception as exc:
            # Do not leak API URLs, keys, transcript or raw provider payload.
            log.warning('session %s failed: %s', session_id, type(exc).__name__)
            await ws.close(1011, 'gateway error')
        finally:
            for t in (provider_task, reader_task, upstream_task, downlink_task):
                if t is not None:
                    t.cancel()
            bg_tasks = [t for t in (provider_task, reader_task, upstream_task, downlink_task) if t is not None]
            if bg_tasks:
                await asyncio.gather(*bg_tasks, return_exceptions=True)
            if provider is not None:
                try:
                    await asyncio.wait_for(provider.close(), 3)
                except Exception:
                    log.warning('provider close failed')
            self.active = False
            log.info(
                'session=%s provider=%s duration=%.2fs counters=%s',
                session_id,
                self.cfg.provider,
                time.monotonic() - started,
                counters,
            )

    def serve(self):
        if self.cfg.host not in _LOOPBACK_HOSTS:
            log.warning(
                'binding non-loopback host %s: LAN pilot only; keep NEMO_DEVICE_ALLOWLIST set and do not expose plaintext WS publicly',
                self.cfg.host,
            )
        return serve(
            self.handler,
            self.cfg.host,
            self.cfg.port,
            process_request=self.check_request,
            max_size=16384,
            max_queue=16,
            ping_interval=10,
            ping_timeout=10,
            compression=None,
            close_timeout=2,
        )


async def main():
    cfg = Config.env()
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(name)s %(message)s')
    logging.getLogger('websockets').setLevel(logging.WARNING)
    async with Gateway(cfg).serve():
        log.info(
            'Nemo pilot mode=%s %s:%d pacing=%s lead_ms=%d burst=%d preroll=%d idle_s=%d max_s=%d allowlist=%d (max one session)',
            cfg.provider,
            cfg.host,
            cfg.port,
            cfg.pacing_enabled,
            cfg.tts_start_lead_ms,
            cfg.pacing_burst_frames,
            cfg.preroll_max_frames,
            cfg.idle_seconds,
            cfg.max_seconds,
            len(cfg.device_allowlist),
        )
        await asyncio.Future()


if __name__ == '__main__':
    asyncio.run(main())
