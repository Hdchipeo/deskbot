"""Hardened local-first Nemo Voice Gateway pilot (paced downlink, pre-roll, in-session barge-in)."""
import asyncio
import contextlib
import hashlib
import hmac
import http.client
import json
import logging
import math
import os
import re
import ssl
import struct
import tempfile
import threading
import time
import urllib.parse
import uuid
from collections import OrderedDict, deque
from dataclasses import dataclass
from http import HTTPStatus
from websockets.asyncio.server import serve
from websockets.datastructures import Headers
from websockets.exceptions import ConnectionClosed, ConnectionClosedError, ConnectionClosedOK
from websockets.http11 import Response
from .codec import Codec, pack_frame, unpack_frame
from .voice_dsp import DspError, DspTurnFailed, PILOT_PERSONA, PROFILE, VoiceDsp, process_preview_wav
from .providers import (
    MockProvider,
    GeminiProvider,
    ProviderError,
    VOICE_PERSONAS,
    synthesize_voice_preview,
    wrap_pcm16_wav,
)

log = logging.getLogger('nemo')

_LOOPBACK_HOSTS = {'127.0.0.1', '::1', 'localhost'}
_SENTENCE_BREAKS = frozenset('.?!。？！\n')
_NEGOTIATED_DURATIONS = (20, 40, 60)
_PREVIEW_VOICE_RE = re.compile(r'[A-Za-z0-9_-]{0,32}')
_PREVIEW_LANGS = frozenset({'vi-VN', 'en-US'})
_PREVIEW_CACHE_DIR = os.path.join(tempfile.gettempdir(), 'nemo_voice_preview_cache')
_TOKEN_RE = re.compile(r'^nv1\.([a-z0-9][a-z0-9-]{2,22})\.([1-9][0-9]{0,8})\.([a-f0-9]{32})$')
_WAKE_ID_RE = re.compile(r'^[A-Za-z0-9_-]{4,48}$')


def _pcm_rms(pcm: bytes) -> float:
    """Fast stdlib RMS energy estimator (O(N/4) sampling, ~<20 us per 60ms frame)."""
    even = len(pcm) - (len(pcm) % 2)
    if even < 32:
        return 0.0
    samples = memoryview(pcm)[:even].cast('h')[::4]
    if not samples:
        return 0.0
    acc = 0.0
    for s in samples:
        acc += float(s * s)
    return math.sqrt(acc / len(samples))


def _pcm_has_speech(pcm: bytes, rms_threshold: float = 450.0) -> bool:
    """Fast stdlib RMS voice-energy detector to suppress wake greeting when user already spoke."""
    return _pcm_rms(pcm) >= rms_threshold


def _classify_fault_domain(close_reason: str, dsp_degraded: bool = False) -> str:
    if close_reason in ('client_close', 'idle_timeout', 'max_duration', 'cancelled'):
        return 'none'
    if close_reason.startswith('provider_'):
        return 'provider_gemini'
    if close_reason.startswith('dsp_') or dsp_degraded:
        return 'dsp'
    if close_reason in ('downlink_send_timeout', 'upstream_backpressure'):
        return 'audio_queue'
    if close_reason in ('control_unreachable', 'ping_timeout', 'ws_err_1006', 'hello_timeout'):
        return 'tunnel_edge'
    if close_reason.startswith('ws_err_'):
        return 'wifi_tls'
    return 'gateway'


def _current_day_key():
    """Return UTC+7 YYYY-MM-DD matching the control-plane daily quota boundary."""
    return time.strftime('%Y-%m-%d', time.gmtime(time.time() + 7 * 3600))


def derive_device_token(secret: str, device_id: str, token_version: int) -> str:
    """Derive nv1.<device_id>.<ver>.<hex32> matching Cloudflare Worker HMAC."""
    msg = f'nv1:{device_id}:{token_version}'.encode('utf-8')
    hex32 = hmac.new(secret.encode('utf-8'), msg, hashlib.sha256).hexdigest()[:32]
    return f'nv1.{device_id}.{token_version}.{hex32}'


def verify_device_token(secret: str, token: str):
    """Validate nv1 HMAC device token locally without a network round-trip."""
    if not secret or len(secret) < 24 or not isinstance(token, str):
        return None
    match = _TOKEN_RE.match(token)
    if not match:
        return None
    device_id = match.group(1)
    token_version = int(match.group(2))
    expected = derive_device_token(secret, device_id, token_version)
    if not hmac.compare_digest(token, expected):
        return None
    return device_id, token_version


def _env_bool(name, default):
    raw = os.getenv(name)
    if raw is None or raw == '':
        return default
    return raw.strip().lower() in ('1', 'true', 'yes', 'on')


_DEVICE_ID_RE = re.compile(r'^[A-Za-z0-9][A-Za-z0-9_-]{0,31}$')


class UsageOutbox:
    """Bounded, idempotent, optionally disk-spooled outbox for Gateway usage reports."""

    def __init__(self, spool_path='', max_pending=512, retry_base_s=0.25, max_backoff_s=15.0):
        self.spool_path = spool_path
        self.max_pending = max_pending
        self.retry_base_s = retry_base_s
        self.max_backoff_s = max_backoff_s
        self._items = OrderedDict()  # session_id -> {payload, attempts, next_retry_at}
        self._lock = asyncio.Lock()
        self._load()

    def pending_count(self):
        return len(self._items)

    def _load(self):
        if not self.spool_path or not os.path.isfile(self.spool_path):
            return
        try:
            with open(self.spool_path, 'r', encoding='utf-8') as f:
                for line in f:
                    raw = line.strip()
                    if not raw:
                        continue
                    try:
                        rec = json.loads(raw)
                        payload = rec.get('payload')
                        if isinstance(payload, dict) and payload.get('session_id'):
                            sid = str(payload['session_id'])
                            if sid not in self._items and len(self._items) < self.max_pending:
                                self._items[sid] = {
                                    'payload': payload,
                                    'attempts': int(rec.get('attempts') or 0),
                                    'next_retry_at': 0.0,
                                }
                    except Exception:
                        continue
        except OSError:
            log.warning('usage outbox load failed path=%s', self.spool_path)

    def _persist(self):
        if not self.spool_path:
            return
        parent = os.path.dirname(self.spool_path)
        if parent:
            os.makedirs(parent, exist_ok=True)
        tmp_path = f'{self.spool_path}.{os.getpid()}.tmp'
        try:
            with open(tmp_path, 'w', encoding='utf-8') as f:
                for rec in self._items.values():
                    f.write(json.dumps({
                        'payload': rec['payload'],
                        'attempts': rec['attempts'],
                    }, ensure_ascii=False) + '\n')
                f.flush()
                os.fsync(f.fileno())
            os.chmod(tmp_path, 0o600)
            os.replace(tmp_path, self.spool_path)
        except OSError:
            log.warning('usage outbox persist failed path=%s', self.spool_path)
            try:
                os.unlink(tmp_path)
            except OSError:
                pass

    def enqueue(self, payload):
        sid = str(payload.get('session_id') or '')
        if not sid:
            return False
        if sid in self._items:
            return True
        if len(self._items) >= self.max_pending:
            dropped_sid, _ = self._items.popitem(last=False)
            log.warning('usage outbox full; dropped oldest session_id=%s', dropped_sid)
        self._items[sid] = {'payload': dict(payload), 'attempts': 0, 'next_retry_at': 0.0}
        self._persist()
        return True

    async def flush_once(self, control_post_fn, force=False, target_sid=None):
        async with self._lock:
            delivered = 0
            dirty = False
            now = time.monotonic()
            keys = [target_sid] if target_sid is not None else list(self._items.keys())
            for sid in keys:
                rec = self._items.get(sid)
                if rec is None:
                    continue
                if not force and now < rec['next_retry_at']:
                    continue
                try:
                    status, body = await control_post_fn(
                        '/api/internal/voice-gateway/usage',
                        rec['payload'],
                        timeout=4.0,
                    )
                    if 200 <= status < 300 and (not isinstance(body, dict) or body.get('ok', True) is not False):
                        self._items.pop(sid, None)
                        delivered += 1
                        dirty = True
                        continue
                    if status in (400, 401, 403):
                        log.warning('usage report dropped non-retryable status=%s session_id=%s', status, sid)
                        self._items.pop(sid, None)
                        dirty = True
                        continue
                    rec['attempts'] += 1
                    delay = min(self.max_backoff_s, self.retry_base_s * (2 ** min(rec['attempts'] - 1, 8)))
                    rec['next_retry_at'] = time.monotonic() + delay
                    dirty = True
                    log.warning('usage report retry scheduled status=%s session_id=%s attempt=%d delay=%.2fs',
                                status, sid, rec['attempts'], delay)
                except Exception:
                    rec['attempts'] += 1
                    delay = min(self.max_backoff_s, self.retry_base_s * (2 ** min(rec['attempts'] - 1, 8)))
                    rec['next_retry_at'] = time.monotonic() + delay
                    dirty = True
                    log.warning('usage report retry scheduled err session_id=%s attempt=%d delay=%.2fs',
                                sid, rec['attempts'], delay)
            if dirty:
                self._persist()
            return delivered, len(self._items)

    def next_delay_s(self):
        if not self._items:
            return None
        now = time.monotonic()
        return max(0.02, min(r['next_retry_at'] - now for r in self._items.values()))


class _MaxDurationExpired(Exception):
    """Sentinel raised only when legacy session max_duration expires."""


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
    speaking_stall_seconds: float = 12.0
    ws_send_timeout_s: float = 4.0
    provider_send_timeout_s: float = 4.0
    provider_idle_seconds: int = 12
    warm_standby_seconds: int = 0
    instant_connect: bool = False
    instant_connect_devices: tuple[str, ...] = ('deskbot-01',)
    heartbeat_seconds: int = 25
    max_idle_connections: int = 32
    usage_spool_path: str = ''
    usage_retry_base_s: float = 0.25
    wake_greeting_enabled: bool = False
    final_transcript_attempts: int = 3
    final_transcript_timeout_s: float = 1.5
    final_transcript_backoff_s: float = 0.25
    language: str = 'vi-VN'
    device_allowlist: tuple[str, ...] = ()
    pacing_enabled: bool = True
    pacing_burst_frames: int = 8
    tts_start_lead_ms: int = 60
    preroll_max_frames: int = 50
    abort_closes_session: bool = False
    mock_auto_trigger_frames: int = 15
    max_concurrent_sessions: int = 1
    control_url: str = ''
    control_secret: str = ''
    control_conn_idle_s: float = 20.0
    auth_cache_ttl_s: int = 300
    voice_persona: str = ''
    dsp_worker: str = ''
    dsp_devices: tuple[str, ...] = ()

    @property
    def final_transcript_drain_timeout_s(self) -> float:
        retry_budget = (
            self.final_transcript_attempts * self.final_transcript_timeout_s
            + max(0, self.final_transcript_attempts - 1) * self.final_transcript_backoff_s
            + 1.5
        )
        return max(6.5, retry_budget)

    @classmethod
    def env(cls):
        raw_allow = os.environ.get('NEMO_DEVICE_ALLOWLIST', '')
        allowlist = tuple(item.strip() for item in raw_allow.split(',') if item.strip())
        control_url = os.environ.get('NEMO_CONTROL_URL', '').strip().rstrip('/')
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
            speaking_stall_seconds=float(os.environ.get('NEMO_SPEAKING_STALL_SECONDS', '12.0')),
            ws_send_timeout_s=float(os.environ.get('NEMO_WS_SEND_TIMEOUT_S', '4.0')),
            provider_send_timeout_s=float(os.environ.get('NEMO_PROVIDER_SEND_TIMEOUT_S', '4.0')),
            provider_idle_seconds=int(os.environ.get('NEMO_PROVIDER_IDLE_SECONDS', '12')),
            warm_standby_seconds=int(os.environ.get('NEMO_WARM_STANDBY_SECONDS', '0')),
            instant_connect=_env_bool('NEMO_INSTANT_CONNECT', False),
            instant_connect_devices=tuple(
                d.strip() for d in os.environ.get('NEMO_INSTANT_CONNECT_DEVICES', 'deskbot-01').split(',')
                if d.strip()
            ),
            heartbeat_seconds=int(os.environ.get('NEMO_HEARTBEAT_SECONDS', '25')),
            max_idle_connections=int(os.environ.get('NEMO_MAX_IDLE_CONNECTIONS', '32')),
            usage_spool_path=os.environ.get('NEMO_USAGE_SPOOL_PATH', '').strip(),
            usage_retry_base_s=float(os.environ.get('NEMO_USAGE_RETRY_BASE_S', '0.25')),
            wake_greeting_enabled=_env_bool('NEMO_WAKE_GREETING_ENABLED', False),
            language=os.environ.get('NEMO_LANGUAGE', 'vi-VN'),
            device_allowlist=allowlist,
            pacing_enabled=_env_bool('NEMO_PACING', True),
            pacing_burst_frames=int(os.environ.get('NEMO_PACING_BURST_FRAMES', '8')),
            tts_start_lead_ms=int(os.environ.get('NEMO_TTS_START_LEAD_MS', '60')),
            preroll_max_frames=int(os.environ.get('NEMO_PREROLL_MAX_FRAMES', '50')),
            abort_closes_session=_env_bool('NEMO_ABORT_CLOSES_SESSION', False),
            mock_auto_trigger_frames=int(os.environ.get('NEMO_MOCK_AUTO_TRIGGER_FRAMES', '15')),
            max_concurrent_sessions=int(os.environ.get('NEMO_MAX_CONCURRENT_SESSIONS', '5')),
            control_url=control_url,
            control_secret=os.environ.get('NEMO_CONTROL_SECRET', '').strip(),
            control_conn_idle_s=float(os.environ.get('NEMO_CONTROL_CONN_IDLE_S', '20.0')),
            auth_cache_ttl_s=int(os.environ.get('NEMO_AUTH_CACHE_TTL_S', '300')),
            voice_persona=os.environ.get('NEMO_GEMINI_PERSONA', '').strip(),
            dsp_worker=os.environ.get('NEMO_DSP_WORKER', '').strip(),
            dsp_devices=tuple(
                device.strip() for device in os.environ.get('NEMO_DSP_DEVICES', '').split(',')
                if device.strip()
            ),
        )
        if cfg.voice_persona and cfg.voice_persona not in VOICE_PERSONAS:
            raise SystemExit('Unknown NEMO_GEMINI_PERSONA')
        if cfg.dsp_worker and not os.path.isabs(cfg.dsp_worker):
            raise SystemExit('NEMO_DSP_WORKER must be an absolute path')
        if any(not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_-]{0,31}', device) for device in cfg.dsp_devices):
            raise SystemExit('Invalid NEMO_DSP_DEVICES entry')
        if cfg.control_url:
            if len(cfg.control_secret) < 24:
                raise SystemExit('NEMO_CONTROL_SECRET must be at least 24 characters when NEMO_CONTROL_URL is set')
        elif len(cfg.token) < 24:
            raise SystemExit('Generate a random NEMO_TOKEN of at least 24 characters')
        if cfg.provider not in ('mock', 'gemini'):
            raise SystemExit('NEMO_PROVIDER must be mock or gemini')
        if cfg.provider == 'gemini' and (not cfg.key or os.getenv('NEMO_LIVE_CONFIRM') != 'YES'):
            raise SystemExit('Live mode requires GEMINI_API_KEY and explicit NEMO_LIVE_CONFIRM=YES')
        if not 10 <= cfg.max_seconds <= 300 or not 5 <= cfg.idle_seconds <= 60:
            raise SystemExit('Pilot session/idle limits exceed allowed range')
        if not 1.0 <= cfg.speaking_stall_seconds <= 60.0:
            raise SystemExit('NEMO_SPEAKING_STALL_SECONDS must be 1.0..60.0')
        if not 0.5 <= cfg.ws_send_timeout_s <= 30.0:
            raise SystemExit('NEMO_WS_SEND_TIMEOUT_S must be 0.5..30.0')
        if not 0.5 <= cfg.provider_send_timeout_s <= 30.0:
            raise SystemExit('NEMO_PROVIDER_SEND_TIMEOUT_S must be 0.5..30.0')
        if not 2 <= cfg.provider_idle_seconds <= 60:
            raise SystemExit('NEMO_PROVIDER_IDLE_SECONDS must be 2..60')
        if not 0 <= cfg.warm_standby_seconds <= 120:
            raise SystemExit('NEMO_WARM_STANDBY_SECONDS must be 0..120')
        if not 5 <= cfg.heartbeat_seconds <= 60:
            raise SystemExit('NEMO_HEARTBEAT_SECONDS must be 5..60')
        if not 1 <= cfg.max_idle_connections <= 200:
            raise SystemExit('NEMO_MAX_IDLE_CONNECTIONS must be 1..200')
        if any(not _DEVICE_ID_RE.fullmatch(d) for d in cfg.instant_connect_devices):
            raise SystemExit('Invalid NEMO_INSTANT_CONNECT_DEVICES entry')
        if cfg.usage_spool_path and not os.path.isabs(cfg.usage_spool_path):
            raise SystemExit('NEMO_USAGE_SPOOL_PATH must be an absolute path')
        if not 0.01 <= cfg.usage_retry_base_s <= 5.0:
            raise SystemExit('NEMO_USAGE_RETRY_BASE_S must be 0.01..5.0')
        if not 1 <= cfg.max_concurrent_sessions <= 50:
            raise SystemExit('NEMO_MAX_CONCURRENT_SESSIONS must be 1..50')
        if not 0 <= cfg.auth_cache_ttl_s <= 300:
            raise SystemExit('NEMO_AUTH_CACHE_TTL_S must be 0..300')
        if not 5.0 <= cfg.control_conn_idle_s <= 60.0:
            raise SystemExit('NEMO_CONTROL_CONN_IDLE_S must be 5.0..60.0')
        if not 1 <= cfg.pacing_burst_frames <= 12:
            raise SystemExit('NEMO_PACING_BURST_FRAMES must be 1..12')
        if not 0 <= cfg.tts_start_lead_ms <= 250:
            raise SystemExit('NEMO_TTS_START_LEAD_MS must be 0..250')
        if not 1 <= cfg.preroll_max_frames <= 80:
            raise SystemExit('NEMO_PREROLL_MAX_FRAMES must be 1..80')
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
    def __init__(self, cfg, provider_factory=None, control_client=None, preview_synth=None):
        self.cfg = cfg
        self._active_sessions = set()
        self._idle_connections = set()
        self._idle_device_ws = {}  # device_id -> (session_id, ws) for failover standby dedup
        self._active_previews = 0
        self.factory = provider_factory
        self._control_client = control_client
        self._preview_synth = preview_synth
        self._auth_cache = {}
        self._auth_lock = threading.Lock()
        self._auth_conn = None
        self._auth_conn_last_used = 0.0
        self._control_lock = threading.Lock()
        self._control_conn = None
        self._control_conn_last_used = 0.0
        self._control_parsed = urllib.parse.urlsplit(cfg.control_url) if cfg.control_url else None
        self._ssl_ctx = ssl.create_default_context()
        self._recent_metrics = deque(maxlen=200)
        self._usage_outbox = UsageOutbox(
            spool_path=cfg.usage_spool_path,
            retry_base_s=cfg.usage_retry_base_s,
        )
        self._usage_flush_task = None

    def _is_instant_connect_device(self, device_id):
        return bool(
            self.cfg.instant_connect
            and device_id
            and device_id in self.cfg.instant_connect_devices
        )

    def _ensure_usage_flusher(self):
        if not self.cfg.control_url or self._usage_outbox.pending_count() == 0:
            return
        if self._usage_flush_task is not None and not self._usage_flush_task.done():
            return
        try:
            loop = asyncio.get_running_loop()
        except RuntimeError:
            return
        self._usage_flush_task = loop.create_task(self._usage_flush_loop())

    async def _usage_flush_loop(self):
        while self._usage_outbox.pending_count() > 0:
            delay = self._usage_outbox.next_delay_s()
            if delay is None:
                break
            await asyncio.sleep(delay)
            await self._usage_outbox.flush_once(self._control_post)

    async def flush_usage_outbox(self, force=True):
        return await self._usage_outbox.flush_once(self._control_post, force=force)

    async def _enqueue_and_send_usage(self, payload):
        self._usage_outbox.enqueue(payload)
        sid = str(payload.get('session_id') or '')
        await self._usage_outbox.flush_once(self._control_post, force=True, target_sid=sid)
        if self._usage_outbox.pending_count() > 0:
            self._ensure_usage_flusher()

    @property
    def active_count(self):
        return len(self._active_sessions)

    @property
    def idle_count(self):
        return len(self._idle_connections)

    @property
    def recent_metrics(self):
        return list(self._recent_metrics)

    @property
    def active(self):
        return bool(self._active_sessions)

    def _default_factory(self, model=None, language=None, voice=None, preset='vi_general', custom_prompt='', persona=''):
        if self.cfg.provider == 'gemini':
            return GeminiProvider(
                self.cfg.key,
                model=model or self.cfg.model,
                language=language or self.cfg.language,
                voice=voice if voice is not None else self.cfg.voice,
                preset=preset or 'vi_general',
                custom_prompt=custom_prompt or '',
                persona=persona or '',
                ssl_ctx=self._ssl_ctx,
            )
        return MockProvider(auto_trigger_frames=self.cfg.mock_auto_trigger_frames)

    def _create_provider(self, overrides):
        if self.factory is not None:
            return self.factory()
        return self._default_factory(
            model=overrides.get('model'),
            language=overrides.get('language'),
            voice=overrides.get('voice'),
            preset=overrides.get('preset', 'vi_general'),
            custom_prompt=overrides.get('custom_prompt', ''),
            persona=overrides.get('persona', ''),
        )

    def _get_cached_auth(self, device_id, token_version):
        if self.cfg.auth_cache_ttl_s <= 0:
            return None
        entry = self._auth_cache.get(device_id)
        if not entry:
            return None
        if time.monotonic() >= entry['expires_at']:
            return None
        if entry['token_version'] != token_version:
            return None
        if entry['day'] != _current_day_key():
            return None
        if entry['remaining_device_sec'] <= 0 or entry['remaining_fleet_sec'] <= 0:
            return None
        return entry

    def _store_cached_auth(self, device_id, token_version, auth_body):
        if self.cfg.auth_cache_ttl_s <= 0:
            return
        self._auth_cache[device_id] = {
            'expires_at': time.monotonic() + self.cfg.auth_cache_ttl_s,
            'token_version': token_version,
            'require_fresh_snapshot': auth_body.get('require_fresh_snapshot') is True,
            'day': str(auth_body.get('day') or _current_day_key()),
            'config': dict(auth_body.get('config') or {}),
            'remaining_device_sec': max(0, int(auth_body.get('remaining_device_sec', self.cfg.max_seconds))),
            'remaining_fleet_sec': max(0, int(auth_body.get('remaining_fleet_sec', self.cfg.max_seconds))),
        }

    def _evict_cached_auth(self, device_id):
        self._auth_cache.pop(device_id, None)

    def _deduct_cached_quota(self, device_id, duration_sec):
        if duration_sec <= 0:
            return
        today = _current_day_key()
        entry = self._auth_cache.get(device_id)
        if entry and entry['day'] == today:
            entry['remaining_device_sec'] = max(0, entry['remaining_device_sec'] - duration_sec)
        for item in self._auth_cache.values():
            if item['day'] == today:
                item['remaining_fleet_sec'] = max(0, item['remaining_fleet_sec'] - duration_sec)

    def _close_conn_locked(self, is_auth=False):
        if is_auth:
            conn, self._auth_conn = self._auth_conn, None
        else:
            conn, self._control_conn = self._control_conn, None
        if conn is not None:
            try:
                conn.close()
            except Exception:
                pass

    def _ensure_conn_locked(self, timeout, is_auth=False):
        conn = self._auth_conn if is_auth else self._control_conn
        last_used = self._auth_conn_last_used if is_auth else self._control_conn_last_used
        if conn is not None and (time.monotonic() - last_used) > self.cfg.control_conn_idle_s:
            # Proactively rotate idle keep-alive sockets before Cloudflare drops them silently.
            self._close_conn_locked(is_auth=is_auth)
            conn = None
        if conn is not None:
            conn.timeout = timeout
            if getattr(conn, 'sock', None) is not None:
                conn.sock.settimeout(timeout)
            return conn
        parsed = self._control_parsed
        if parsed.scheme == 'https':
            port = parsed.port or 443
            conn = http.client.HTTPSConnection(parsed.hostname, port, timeout=timeout, context=self._ssl_ctx)
        else:
            port = parsed.port or 80
            conn = http.client.HTTPConnection(parsed.hostname, port, timeout=timeout)
        if is_auth:
            self._auth_conn = conn
        else:
            self._control_conn = conn
        return conn

    def _close_control_conn_locked(self):
        self._close_conn_locked(is_auth=False)

    def _ensure_control_conn_locked(self, timeout):
        return self._ensure_conn_locked(timeout, is_auth=False)

    def _sync_control_post(self, path, payload, timeout):
        if not self._control_parsed or not self._control_parsed.hostname:
            return 503, {'ok': False, 'allowed': False, 'reason': 'control_unreachable'}
        base_path = self._control_parsed.path.rstrip('/')
        full_path = f'{base_path}{path}'
        data = json.dumps(payload).encode('utf-8')
        headers = {
            'Content-Type': 'application/json',
            'X-Voice-Gateway-Secret': self.cfg.control_secret,
            'User-Agent': 'NemoVoiceGateway/1.0',
            'Connection': 'keep-alive',
        }
        # Isolate latency-critical /authorize from background /usage, /applied, /transcript POSTs
        # so a stalled telemetry request cannot head-of-line-block wake reauthorization.
        is_auth = (path == '/api/internal/voice-gateway/authorize')
        lock = self._auth_lock if is_auth else self._control_lock
        with lock:
            for attempt in range(2):
                try:
                    conn = self._ensure_conn_locked(timeout, is_auth=is_auth)
                    conn.request('POST', full_path, body=data, headers=headers)
                    resp = conn.getresponse()
                    raw = resp.read()
                    status = resp.status
                    if resp.will_close:
                        self._close_conn_locked(is_auth=is_auth)
                    elif is_auth:
                        self._auth_conn_last_used = time.monotonic()
                    else:
                        self._control_conn_last_used = time.monotonic()
                    try:
                        body = json.loads(raw.decode('utf-8')) if raw else {}
                    except Exception:
                        body = {'ok': False, 'allowed': False, 'reason': 'control_http_error'}
                    return status, body
                except (http.client.HTTPException, OSError, ssl.SSLError):
                    self._close_conn_locked(is_auth=is_auth)
                    if attempt == 1:
                        return 503, {'ok': False, 'allowed': False, 'reason': 'control_unreachable'}
        return 503, {'ok': False, 'allowed': False, 'reason': 'control_unreachable'}

    async def _control_post(self, path, payload, timeout=4.0):
        if self._control_client is not None:
            return await self._control_client(path, payload, timeout)
        return await asyncio.to_thread(self._sync_control_post, path, payload, timeout)

    def _binary_response(self, status_code, reason_phrase, content_type, body: bytes, cache_control='no-store'):
        return Response(
            status_code,
            reason_phrase,
            Headers([
                ('Content-Type', content_type),
                ('Content-Length', str(len(body))),
                ('Cache-Control', cache_control),
            ]),
            body,
        )

    def _dsp_worker(self, device_id, voice, language, persona, model):
        if (
            device_id in self.cfg.dsp_devices and voice == 'Zephyr'
            and language == 'vi-VN' and persona == PILOT_PERSONA and model == 'gemini-live-1'
        ):
            return self.cfg.dsp_worker
        return ''

    async def _handle_preview_request(self, request):
        secret = self.cfg.control_secret
        if not secret or len(secret) < 24:
            return self._binary_response(503, 'Service Unavailable', 'application/json', b'{"ok":false,"error":"preview_unavailable"}')
        provided = request.headers.get('X-Voice-Gateway-Secret', '')
        if not hmac.compare_digest(provided, secret):
            return self._binary_response(401, 'Unauthorized', 'application/json', b'{"ok":false,"error":"unauthorized"}')

        parsed = urllib.parse.urlsplit(request.path)
        qs = urllib.parse.parse_qs(parsed.query, keep_blank_values=True)
        voice = (qs.get('voice', [''])[0] or '').strip()
        language = (qs.get('language', ['vi-VN'])[0] or 'vi-VN').strip()
        # The authenticated Cloud caller owns the curated voice catalog.
        persona = request.headers.get('X-Nemo-Voice-Persona', '')
        device_id = request.headers.get('X-Nemo-DSP-Device', '')
        worker = self._dsp_worker(device_id, voice, language, persona, self.cfg.model)

        async def respond_with_wav(raw):
            try:
                wav = await process_preview_wav(raw, worker)
            except (ValueError, EOFError):
                return self._binary_response(
                    503, 'Service Unavailable', 'application/json', b'{"ok":false,"error":"preview_invalid_audio"}',
                )
            cache_control = 'private, no-store' if device_id else 'public, max-age=86400'
            return self._binary_response(200, 'OK', 'audio/wav', wav, cache_control)

        if (
            not _PREVIEW_VOICE_RE.fullmatch(voice)
            or language not in _PREVIEW_LANGS
            or (persona and persona not in VOICE_PERSONAS)
        ):
            return self._binary_response(400, 'Bad Request', 'application/json', b'{"ok":false,"error":"invalid_params"}')

        os.makedirs(_PREVIEW_CACHE_DIR, exist_ok=True)
        cache_key = hashlib.sha256(
            json.dumps([self.cfg.model, voice, language, persona, 'live-preview-v2']).encode()
        ).hexdigest()
        cache_path = os.path.join(_PREVIEW_CACHE_DIR, f'{cache_key}.wav')
        if persona and self.cfg.provider != 'gemini' and self._preview_synth is None:
            return self._binary_response(
                503, 'Service Unavailable', 'application/json', b'{"ok":false,"error":"preview_unavailable"}',
            )
        if os.path.isfile(cache_path):
            try:
                with open(cache_path, 'rb') as f:
                    cached = f.read()
                if len(cached) >= 44 and cached[:4] == b'RIFF':
                    return await respond_with_wav(cached)
            except OSError:
                pass

        try:
            if self._preview_synth is not None:
                wav = await self._preview_synth(voice, language)
            elif self.cfg.provider == 'mock':
                freq = 520.0 if voice in ('Aoede', 'Kore') else 440.0
                sample_count = 24000 * 350 // 1000
                pcm = b''.join(
                    struct.pack('<h', int(4000 * math.sin(2 * math.pi * freq * i / 24000)))
                    for i in range(sample_count)
                )
                wav = wrap_pcm16_wav(pcm, sample_rate=24000, channels=1)
            else:
                wav = await synthesize_voice_preview(self.cfg.key, self.cfg.model, voice, language, persona)
        except ProviderError as exc:
            err_body = json.dumps({'ok': False, 'error': exc.code}).encode('utf-8')
            return self._binary_response(503, 'Service Unavailable', 'application/json', err_body)
        except Exception:
            return self._binary_response(503, 'Service Unavailable', 'application/json', b'{"ok":false,"error":"preview_unavailable"}')

        if len(wav) < 44 or wav[:4] != b'RIFF':
            return self._binary_response(503, 'Service Unavailable', 'application/json', b'{"ok":false,"error":"preview_invalid_audio"}')

        if self.cfg.provider != 'mock' or self._preview_synth is not None:
            try:
                tmp_path = f'{cache_path}.{os.getpid()}.tmp'
                with open(tmp_path, 'wb') as f:
                    f.write(wav)
                os.replace(tmp_path, cache_path)
            except OSError:
                pass

        return await respond_with_wav(wav)

    async def _render_studio_preview(self, ws):
        if self._active_previews >= 2 or not self.cfg.dsp_worker:
            await ws.close(1013, 'preview busy or unavailable')
            return
        self._active_previews += 1
        try:
            async with asyncio.timeout(6):
                settings = json.loads(await ws.recv())
                pitch, formant = settings['pitch'], settings['formant']
                if (type(pitch) not in (float, int) or type(formant) not in (float, int)
                        or not -4 <= pitch <= 4 or not .95 <= formant <= 1.08):
                    raise ValueError('invalid preview parameters')
                size = settings['wav_bytes']
                if type(size) is not int or not 44 <= size <= 512 * 1024:
                    raise ValueError('invalid preview payload')
                wav = bytearray()
                while len(wav) < size:
                    chunk = await ws.recv()
                    if not isinstance(chunk, bytes) or not 0 < len(chunk) <= min(8192, size - len(wav)):
                        raise ValueError('invalid preview chunk')
                    wav.extend(chunk)
                result = await process_preview_wav(wav, self.cfg.dsp_worker, parameters=(pitch, formant), strict=True)
                await ws.send(result)
        except (TimeoutError, ValueError, DspError, TypeError, KeyError):
            await ws.close(1011, 'preview processing failed')
        except ConnectionClosed:
            pass
        finally:
            self._active_previews -= 1

    async def check_request(self, conn, request):
        path = request.path.split('?', 1)[0]
        if path == '/healthz':
            if 'metrics=1' in request.path and self.cfg.host in _LOOPBACK_HOSTS:
                payload = json.dumps({
                    'ok': True,
                    'active': len(self._active_sessions),
                    'idle': len(self._idle_connections),
                    'usage_pending': self._usage_outbox.pending_count(),
                    'recent': self.recent_metrics,
                }).encode('utf-8')
                return self._binary_response(200, 'OK', 'application/json', payload)
            return conn.respond(HTTPStatus.OK, 'ok\n')
        if path == '/internal/preview-voice':
            return await self._handle_preview_request(request)
        if path == '/internal/voice-dsp-preview':
            secret = self.cfg.control_secret
            provided = request.headers.get('X-Voice-Gateway-Secret', '')
            if len(secret) < 24 or not hmac.compare_digest(secret, provided):
                return conn.respond(HTTPStatus.UNAUTHORIZED, 'unauthorized\n')
            return None
        if path != '/voice':
            return conn.respond(HTTPStatus.NOT_FOUND, 'not found\n')
        auth_header = request.headers.get('Authorization', '')
        if self.cfg.control_url:
            if not auth_header.startswith('Bearer ') or len(auth_header) < 31:
                return conn.respond(HTTPStatus.UNAUTHORIZED, 'unauthorized\n')
            if self.cfg.device_allowlist:
                logical_id = request.headers.get('X-Nemo-Device-Id', '').strip()
                if logical_id and logical_id not in self.cfg.device_allowlist:
                    return conn.respond(HTTPStatus.FORBIDDEN, 'device not allowed\n')
        else:
            if not hmac.compare_digest(auth_header, 'Bearer ' + self.cfg.token):
                return conn.respond(HTTPStatus.UNAUTHORIZED, 'unauthorized\n')
            if self.cfg.device_allowlist:
                logical_id = request.headers.get('X-Nemo-Device-Id', '').strip()
                hw_id = request.headers.get('Device-Id', '').strip()
                if logical_id not in self.cfg.device_allowlist and hw_id not in self.cfg.device_allowlist:
                    return conn.respond(HTTPStatus.FORBIDDEN, 'device not allowed\n')
        if self.cfg.instant_connect:
            if (len(self._active_sessions) + len(self._idle_connections)) >= (
                self.cfg.max_concurrent_sessions + self.cfg.max_idle_connections
            ):
                return conn.respond(HTTPStatus.SERVICE_UNAVAILABLE, 'capacity full\n')
        elif len(self._active_sessions) >= self.cfg.max_concurrent_sessions:
            return conn.respond(HTTPStatus.SERVICE_UNAVAILABLE, 'pilot busy\n')

    async def handler(self, ws):
        if ws.request.path.split('?', 1)[0] == '/internal/voice-dsp-preview':
            await self._render_studio_preview(ws)
            return
        if self.cfg.instant_connect:
            if (len(self._active_sessions) + len(self._idle_connections)) >= (
                self.cfg.max_concurrent_sessions + self.cfg.max_idle_connections
            ):
                await ws.close(1013, 'capacity full')
                return
        elif len(self._active_sessions) >= self.cfg.max_concurrent_sessions:
            await ws.close(1013, 'pilot busy')
            return
        session_id = uuid.uuid4().hex
        if not self.cfg.instant_connect:
            self._active_sessions.add(session_id)
        self._ensure_usage_flusher()
        started = time.monotonic()
        last_activity = started
        last_output_activity = started
        speaking = False
        emit_tts_stop_once = None
        async def _ws_close_bounded(code, reason, timeout_s=1.0):
            try:
                await asyncio.wait_for(ws.close(code, reason), timeout=timeout_s)
            except Exception:
                pass
        speaking_turn_id = 0
        stop_sent_turns = set()
        stop_sent_order = deque()
        close_reason = 'client_close'
        authorized_device_id = ''
        control_authorized = False
        session_overrides = {
            'model': self.cfg.model,
            'language': self.cfg.language,
            'voice': self.cfg.voice,
            'preset': 'vi_general',
            'custom_prompt': '',
            'persona': self.cfg.voice_persona,
            'wake_greeting_enabled': bool(self.cfg.wake_greeting_enabled),
        }
        eff_idle_seconds = self.cfg.idle_seconds
        eff_max_seconds = self.cfg.max_seconds
        session_input_tokens = 0
        session_output_tokens = 0
        cur_prov_in = 0
        cur_prov_out = 0
        seg_provider_active_ms = 0.0
        seg_in_tokens = 0
        seg_out_tokens = 0
        seg_barge_ins = 0
        seg_underruns = 0
        usage_seq = 0
        active_dialogue_started_at = 0.0
        speech_end_at = 0.0
        last_user_rx_at = 0.0
        last_rem_dev_sec = self.cfg.max_seconds
        last_rem_fleet_sec = self.cfg.max_seconds
        active_resume_wake_id = ''
        session_instant_connect = False
        req_headers_init = ws.request.headers if getattr(ws, 'request', None) is not None else {}
        raw_hdr_wake_id = req_headers_init.get('X-Nemo-Wake-Id', '').strip()
        wake_id = raw_hdr_wake_id if _WAKE_ID_RE.match(raw_hdr_wake_id) else ''
        seen_wake_ids = set()
        seen_wake_order = deque()
        user_speech_active = False
        speech_frame_streak = 0
        loud_frame_streak = 0
        wake_peak_rms = 0.0
        wake_max_streak = 0
        greeting_generation = None
        standby_mode = False
        standby_started_at = 0.0
        provider_started_at = 0.0
        reauth_ready = asyncio.Event()
        reauth_ready.set()
        reauth_ok = True
        reauth_task = None
        verified_device_id = ''
        verified_ver = 0
        auth_token = ''
        auth_logical_id = ''
        auth_hw_id = ''
        counters = {
            'wake_id': wake_id,
            'preconnect_mode': False,
            'idle_pings_rx': 0,
            'input_bytes': 0,
            'input_frames': 0,
            'output_bytes': 0,
            'output_frames': 0,
            'preroll_dropped': 0,
            'upstream_dropped': 0,
            'downlink_queue_peak': 0,
            'downlink_underruns': 0,
            'barge_in_count': 0,
            'mid_speech_stalls': 0,
            'duplicate_tts_suppressed': 0,
            'greeting_triggered': 0,
            'greeting_suppressed': 0,
            'greeting_deduped': 0,
            'warm_ws_reused': 0,
            'provider_idle_closed': 0,
            'provider_sessions': 0,
            'provider_active_ms': 0.0,
            'ws_standby_ms': 0.0,
            'billed_active_sec': 0,
            'transport_ready_ms': None,
            'reauth_ms': None,
            'provider_ready_ms': None,
            'setup_ms': None,
            'auth_ms': None,
            'hello_rx_ms': None,
            'hello_tx_ms': None,
            'first_rx_audio_ms': None,
            'first_tx_audio_ms': None,
            'greeting_first_audio_ms': None,
            'speech_end_to_first_audio_ms': None,
            'auth_cache_hit': False,
            'fault_domain': 'none',
        }
        provider = None
        provider_task = None
        reader_task = None
        upstream_task = None
        downlink_task = None
        revalidate_task = None
        dsp = None
        dsp_task = None
        session_snapshot = None
        ack_tasks = set()
        last_ack_state = None
        auth_snapshot_session_id = session_id
        transcript_task = None
        transcript_queue = asyncio.Queue(maxsize=32) if self.cfg.control_url else None
        user_turn_fragments = []
        assistant_turn_fragments = []
        turn_seq = 0
        active_turn = {
            'user': {'id': None, 'created_at': 0, 'last_sent_at': 0.0, 'last_text': ''},
            'assistant': {'id': None, 'created_at': 0, 'last_sent_at': 0.0, 'last_text': ''},
        }
        provider_ready = asyncio.Event()
        provider_error = None

        def _enqueue_transcript_item(item, is_final):
            if transcript_queue is None:
                return
            if transcript_queue.full():
                # Prefer dropping an older non-final snapshot so final persisted turns survive.
                kept = []
                dropped_partial = False
                while True:
                    try:
                        existing = transcript_queue.get_nowait()
                    except asyncio.QueueEmpty:
                        break
                    if not dropped_partial and isinstance(existing, dict) and existing.get('final') is False:
                        dropped_partial = True
                        continue
                    kept.append(existing)
                if not dropped_partial and kept:
                    kept.pop(0)
                for k in kept:
                    try:
                        transcript_queue.put_nowait(k)
                    except asyncio.QueueFull:
                        break
            try:
                transcript_queue.put_nowait(item)
            except asyncio.QueueFull:
                if is_final:
                    log.warning('transcript final dropped queue full session=%s', session_id)

        def emit_transcript(role, final=False, interrupted=False):
            nonlocal turn_seq
            frags = user_turn_fragments if role == 'user' else assistant_turn_fragments
            state_slot = active_turn[role]
            if not frags:
                if final:
                    state_slot['id'] = None
                    state_slot['created_at'] = 0
                    state_slot['last_sent_at'] = 0.0
                    state_slot['last_text'] = ''
                return
            combined = ' '.join(''.join(frags).split())[:2000]
            if final:
                frags.clear()
            if not combined:
                if final:
                    state_slot['id'] = None
                    state_slot['created_at'] = 0
                    state_slot['last_sent_at'] = 0.0
                    state_slot['last_text'] = ''
                return
            if (
                transcript_queue is None
                or not self.cfg.control_url
                or not control_authorized
                or not authorized_device_id
            ):
                if final:
                    state_slot['id'] = None
                    state_slot['created_at'] = 0
                    state_slot['last_sent_at'] = 0.0
                    state_slot['last_text'] = ''
                return

            if state_slot['id'] is None:
                turn_seq += 1
                state_slot['id'] = f'{session_id}_{turn_seq}_{role}'
                state_slot['created_at'] = int(time.time() * 1000)
                state_slot['last_sent_at'] = 0.0
                state_slot['last_text'] = ''

            now_m = time.monotonic()
            if not final:
                if combined == state_slot['last_text']:
                    return
                delta_chars = len(combined) - len(state_slot['last_text'])
                elapsed_s = now_m - state_slot['last_sent_at']
                hit_punct = combined.endswith(('.', '?', '!', ',', '…'))
                if state_slot['last_sent_at'] > 0.0 and elapsed_s < 0.22 and delta_chars < 24 and not hit_punct:
                    return

            item = {
                'id': state_slot['id'],
                'session_id': session_id,
                'device_id': authorized_device_id,
                'role': role,
                'text': combined,
                'interrupted': bool(interrupted),
                'final': bool(final),
                'created_at': state_slot['created_at'],
            }
            if session_snapshot is not None:
                item['ownership_epoch'] = session_snapshot['ownership_epoch']
            if final:
                state_slot['id'] = None
                state_slot['created_at'] = 0
                state_slot['last_sent_at'] = 0.0
                state_slot['last_text'] = ''
            else:
                state_slot['last_sent_at'] = now_m
                state_slot['last_text'] = combined
            _enqueue_transcript_item(item, is_final=final)

        def flush_transcript(role, interrupted=False):
            emit_transcript(role, final=True, interrupted=interrupted)

        async def transcript_sender():
            while True:
                item = await transcript_queue.get()
                if item is None:
                    break
                is_final = bool(item.get('final'))
                attempts = self.cfg.final_transcript_attempts if is_final else 1
                timeout_s = self.cfg.final_transcript_timeout_s if is_final else 3.0
                for attempt in range(attempts):
                    try:
                        await self._control_post(
                            '/api/internal/voice-gateway/transcript',
                            item,
                            timeout=timeout_s,
                        )
                        break
                    except Exception:
                        if attempt + 1 < attempts:
                            await asyncio.sleep(self.cfg.final_transcript_backoff_s)
                            continue
                        # Never log transcript contents.
                        log.warning('transcript sync failed session=%s final=%s', session_id, is_final)

        def fold_provider_usage():
            nonlocal session_input_tokens, session_output_tokens, cur_prov_in, cur_prov_out
            nonlocal seg_in_tokens, seg_out_tokens
            session_input_tokens += cur_prov_in
            session_output_tokens += cur_prov_out
            seg_in_tokens += cur_prov_in
            seg_out_tokens += cur_prov_out
            cur_prov_in = 0
            cur_prov_out = 0

        async def report_active_usage_segment(reason_tag):
            nonlocal seg_provider_active_ms, seg_in_tokens, seg_out_tokens
            nonlocal seg_barge_ins, seg_underruns, usage_seq
            if not (self.cfg.control_url and control_authorized and authorized_device_id):
                return
            if seg_provider_active_ms <= 0.0 and seg_in_tokens == 0 and seg_out_tokens == 0:
                return
            usage_seq += 1
            seg_sec = max(1, int(round(seg_provider_active_ms / 1000.0))) if seg_provider_active_ms > 0.0 else 0
            payload = {
                'session_id': f'{session_id}_s{usage_seq}',
                'device_id': authorized_device_id,
                'provider': self.cfg.provider,
                'model': session_overrides.get('model') or self.cfg.model,
                'duration_sec': seg_sec,
                'input_tokens': seg_in_tokens,
                'output_tokens': seg_out_tokens,
                'barge_in_count': max(0, counters['barge_in_count'] - seg_barge_ins),
                'underruns': max(0, counters['downlink_underruns'] - seg_underruns),
                'close_reason': reason_tag,
            }
            seg_provider_active_ms = 0.0
            seg_in_tokens = 0
            seg_out_tokens = 0
            seg_barge_ins = counters['barge_in_count']
            seg_underruns = counters['downlink_underruns']
            counters['billed_active_sec'] += seg_sec
            self._deduct_cached_quota(authorized_device_id, seg_sec)
            await self._enqueue_and_send_usage(payload)

        def apply_auth_policy(remote_cfg, rem_dev, rem_fleet, snapshot=None):
            nonlocal session_overrides, eff_idle_seconds, eff_max_seconds, session_snapshot
            nonlocal last_rem_dev_sec, last_rem_fleet_sec
            last_rem_dev_sec = int(rem_dev)
            last_rem_fleet_sec = int(rem_fleet)
            if isinstance(snapshot, dict) and snapshot.get('schema_version') == 1:
                session_snapshot = snapshot
                remote_cfg = {**remote_cfg, **{
                    name: snapshot[name] for name in ('voice', 'language', 'model', 'voice_persona')
                    if name in snapshot
                }}
            session_overrides = {
                'model': str(remote_cfg.get('model') or self.cfg.model),
                'language': str(remote_cfg.get('language') or self.cfg.language),
                'voice': str(remote_cfg.get('voice') if remote_cfg.get('voice') is not None else self.cfg.voice),
                'preset': str(remote_cfg.get('preset') or 'vi_general'),
                'persona': str(remote_cfg.get('voice_persona') or ''),
                'custom_prompt': str(remote_cfg.get('custom_prompt') or '').strip()[:500],
                'wake_greeting_enabled': bool(remote_cfg.get('wake_greeting_enabled', self.cfg.wake_greeting_enabled)),
            }
            if isinstance(remote_cfg.get('idle_seconds'), int):
                eff_idle_seconds = max(5, min(60, remote_cfg['idle_seconds']))
            cfg_max = self.cfg.max_seconds
            if isinstance(remote_cfg.get('max_seconds'), int):
                cfg_max = max(30, min(300, remote_cfg['max_seconds']))
            eff_max_seconds = max(10, min(cfg_max, int(rem_dev), int(rem_fleet)))

        try:
            prefetched_hello_raw = None
            if self.cfg.control_url:
                auth_t0 = time.monotonic()
                req_headers = ws.request.headers if getattr(ws, 'request', None) is not None else {}
                auth_header = req_headers.get('Authorization', '')
                token = auth_header[7:].strip() if auth_header.startswith('Bearer ') else ''
                logical_id = req_headers.get('X-Nemo-Device-Id', '').strip()
                hw_id = req_headers.get('Device-Id', '').strip()
                auth_token = token
                auth_logical_id = logical_id
                auth_hw_id = hw_id

                verified = verify_device_token(self.cfg.control_secret, token)
                if verified is None:
                    close_reason = 'invalid_token'
                    counters['auth_ms'] = round((time.monotonic() - auth_t0) * 1000, 1)
                    await ws.close(1008, 'invalid_token')
                    return
                verified_device_id, verified_ver = verified
                if logical_id and logical_id != verified_device_id:
                    close_reason = 'device_mismatch'
                    counters['auth_ms'] = round((time.monotonic() - auth_t0) * 1000, 1)
                    await ws.close(1008, 'device_mismatch')
                    return
                if self.cfg.device_allowlist and verified_device_id not in self.cfg.device_allowlist:
                    close_reason = 'device_not_allowed'
                    counters['auth_ms'] = round((time.monotonic() - auth_t0) * 1000, 1)
                    await ws.close(1008, 'device_not_allowed')
                    return

                async def revalidate_in_bg():
                    nonlocal close_reason
                    st, body = await self._control_post(
                        '/api/internal/voice-gateway/authorize',
                        {'token': token, 'device_id': logical_id, 'hw_id': hw_id},
                        timeout=4.0,
                    )
                    if st == 200 and body.get('allowed'):
                        self._store_cached_auth(verified_device_id, verified_ver, body)
                        return
                    reason = str(body.get('reason') or 'denied')[:48]
                    if st in (400, 401, 403, 429, 503) and reason != 'control_unreachable' and not body.get('allowed'):
                        self._evict_cached_auth(verified_device_id)
                        close_reason = reason
                        close_code = 1008 if st in (400, 401, 403) else 1013
                        await ws.close(close_code, reason)

                cached = self._get_cached_auth(verified_device_id, verified_ver)
                if cached is not None and not cached['require_fresh_snapshot']:
                    counters['auth_cache_hit'] = True
                    counters['auth_ms'] = round((time.monotonic() - auth_t0) * 1000, 1)
                    control_authorized = True
                    authorized_device_id = verified_device_id
                    session_instant_connect = self._is_instant_connect_device(authorized_device_id)
                    apply_auth_policy(
                        cached['config'],
                        cached['remaining_device_sec'],
                        cached['remaining_fleet_sec'],
                    )
                    revalidate_task = asyncio.create_task(revalidate_in_bg())
                else:
                    # Overlap cold control-plane authorization with receiving client hello.
                    auth_task = asyncio.create_task(
                        self._control_post(
                            '/api/internal/voice-gateway/authorize',
                            {'token': token, 'device_id': logical_id, 'hw_id': hw_id,
                             'snapshot_version': 1, 'session_id': session_id},
                            timeout=4.0,
                        )
                    )
                    hello_task = asyncio.create_task(asyncio.wait_for(ws.recv(), 5))
                    try:
                        done, _ = await asyncio.wait(
                            {auth_task, hello_task},
                            return_when=asyncio.FIRST_COMPLETED,
                        )
                        if auth_task in done:
                            status_code, auth_body = auth_task.result()
                        else:
                            status_code, auth_body = await auth_task
                        counters['auth_ms'] = round((time.monotonic() - auth_t0) * 1000, 1)
                        if status_code != 200 or not auth_body.get('allowed'):
                            hello_task.cancel()
                            await asyncio.gather(hello_task, return_exceptions=True)
                            self._evict_cached_auth(verified_device_id)
                            reason = str(auth_body.get('reason') or 'denied')[:48]
                            close_code = 1008 if status_code in (400, 401, 403) else 1013
                            close_reason = reason
                            await ws.close(close_code, reason)
                            return
                        self._store_cached_auth(verified_device_id, verified_ver, auth_body)
                        control_authorized = True
                        authorized_device_id = str(auth_body.get('device_id') or verified_device_id)
                        session_instant_connect = self._is_instant_connect_device(authorized_device_id)
                        apply_auth_policy(
                            auth_body.get('config') or {},
                            auth_body.get('remaining_device_sec', self.cfg.max_seconds),
                            auth_body.get('remaining_fleet_sec', self.cfg.max_seconds),
                            auth_body.get('snapshot'),
                        )
                        prefetched_hello_raw = await hello_task
                    except BaseException:
                        for t in (auth_task, hello_task):
                            if not t.done():
                                t.cancel()
                        await asyncio.gather(auth_task, hello_task, return_exceptions=True)
                        raise

            async with contextlib.nullcontext():
                if transcript_queue is not None and transcript_task is None:
                    transcript_task = asyncio.create_task(transcript_sender())
                hello_raw = prefetched_hello_raw if prefetched_hello_raw is not None else await asyncio.wait_for(ws.recv(), 5)
                counters['hello_rx_ms'] = round((time.monotonic() - started) * 1000, 1)
                hello = json.loads(hello_raw)
                req_headers = ws.request.headers
                local_device_id = req_headers.get('X-Nemo-Device-Id', '')
                if local_device_id not in self.cfg.device_allowlist:
                    local_device_id = ''
                # Never trust unverified X-Nemo-Device-Id when control_url is active.
                device_id = authorized_device_id if self.cfg.control_url else local_device_id
                session_instant_connect = self._is_instant_connect_device(device_id)
                preconnect_requested = bool(hello.get('preconnect') is True and session_instant_connect)
                raw_hello_wake_id = str(hello.get('wake_id') or '').strip()
                if not wake_id and _WAKE_ID_RE.match(raw_hello_wake_id):
                    wake_id = raw_hello_wake_id
                    counters['wake_id'] = wake_id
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

                async def supersede_idle_for_device(dev_id):
                    if not dev_id:
                        return
                    prev = self._idle_device_ws.get(dev_id)
                    if prev is None:
                        return
                    prev_sid, prev_ws = prev
                    if prev_sid == session_id:
                        return
                    self._idle_device_ws.pop(dev_id, None)
                    self._idle_connections.discard(prev_sid)
                    log.info('session=%s superseded idle standby=%s for device=%s', session_id, prev_sid, dev_id)
                    try:
                        await asyncio.wait_for(prev_ws.close(1000, 'superseded'), timeout=0.5)
                    except Exception:
                        pass

                def try_acquire_active_slot():
                    if session_id in self._active_sessions:
                        return True
                    if len(self._active_sessions) >= self.cfg.max_concurrent_sessions:
                        return False
                    self._idle_connections.discard(session_id)
                    if authorized_device_id and (self._idle_device_ws.get(authorized_device_id) or (None,))[0] == session_id:
                        self._idle_device_ws.pop(authorized_device_id, None)
                    self._active_sessions.add(session_id)
                    return True

                def move_to_idle_slot():
                    self._active_sessions.discard(session_id)
                    if session_id in self._idle_connections:
                        if authorized_device_id:
                            self._idle_device_ws[authorized_device_id] = (session_id, ws)
                        return True
                    if len(self._idle_connections) >= self.cfg.max_idle_connections:
                        return False
                    self._idle_connections.add(session_id)
                    if authorized_device_id:
                        self._idle_device_ws[authorized_device_id] = (session_id, ws)
                    return True

                await supersede_idle_for_device(authorized_device_id)
                if preconnect_requested:
                    if not move_to_idle_slot():
                        close_reason = 'idle_capacity_full'
                        await ws.close(1013, 'idle capacity full')
                        return
                elif not try_acquire_active_slot():
                    close_reason = 'pilot_busy'
                    await ws.close(1013, 'pilot busy')
                    return

                requested_dur = ap.get('frame_duration', 60)
                duration = requested_dur if requested_dur in _NEGOTIATED_DURATIONS else 60
                frame_bytes = 24000 * duration // 1000 * 2
                speaking = False
                listen_started = False
                active_generation = 0
                listen_mode = 'auto'
                timestamp = 0
                pcm_buffer = bytearray()
                tx_fragments = []
                pending_sentences = deque()
                preroll = deque()
                pending_end = False
                upstream_queue = asyncio.Queue(maxsize=16)
                downlink_queue = asyncio.Queue(maxsize=max(32, 2400 // duration))
                cancel_event = asyncio.Event()
                send_lock = asyncio.Lock()
                worker = self._dsp_worker(
                    device_id, session_overrides['voice'],
                    'en-US' if session_overrides['preset'] == 'english_practice' else session_overrides['language'],
                    session_overrides['persona'], session_overrides['model'],
                )
                if session_snapshot and session_snapshot.get('dsp_profile') == 'bypass':
                    worker = ''
                dsp = VoiceDsp(worker)
                if worker:
                    counters['dsp_profile'] = PROFILE
                    dsp_task = asyncio.create_task(dsp.prepare())

                def report_applied():
                    nonlocal last_ack_state
                    if session_snapshot is None:
                        return
                    wanted = session_snapshot.get('dsp_profile')
                    actual = PROFILE if worker and not dsp.failed else 'bypass'
                    status = 'degraded' if (wanted is not None and wanted != actual) or dsp.failed else 'applied'
                    if last_ack_state == (actual, status):
                        return
                    last_ack_state = (actual, status)
                    ack_sid = auth_snapshot_session_id
                    ack_snap = session_snapshot

                    async def send_ack():
                        code, _ = await self._control_post(
                            '/api/internal/voice-gateway/applied',
                            {
                                'device_id': device_id, 'session_id': ack_sid,
                                'snapshot_hash': ack_snap['snapshot_hash'],
                                'revision': ack_snap.get('revision'),
                                'ownership_epoch': ack_snap['ownership_epoch'],
                                'actual_dsp': actual, 'status': status,
                            },
                            timeout=2.0,
                        )
                        if code != 200:
                            log.info('voice snapshot ACK response=%s', code)

                    task = asyncio.create_task(send_ack())
                    ack_tasks.add(task)
                    task.add_done_callback(ack_tasks.discard)

                async def _ws_send_bounded(payload):
                    try:
                        await asyncio.wait_for(ws.send(payload), timeout=self.cfg.ws_send_timeout_s)
                    except TimeoutError as exc:
                        nonlocal close_reason
                        close_reason = 'downlink_send_timeout'
                        log.warning('session=%s downlink ws.send timeout after %.1fs; closing socket',
                                    session_id, self.cfg.ws_send_timeout_s)
                        await _ws_close_bounded(1011, 'downlink send timeout', timeout_s=0.5)
                        raise ConnectionClosedError(None, None) from exc

                async def emit_tts_stop_once(generation=None, interrupted=False, send_timeout_s=None):
                    nonlocal speaking

                    async def _locked_send():
                        nonlocal speaking
                        async with send_lock:
                            if generation is not None and generation != active_generation:
                                return False
                            if not speaking or speaking_turn_id in stop_sent_turns:
                                return False
                            stop_sent_turns.add(speaking_turn_id)
                            stop_sent_order.append(speaking_turn_id)
                            while len(stop_sent_order) > 64:
                                stop_sent_turns.discard(stop_sent_order.popleft())
                            speaking = False
                            payload = {'type': 'tts', 'session_id': session_id, 'state': 'stop'}
                            if interrupted:
                                payload['interrupted'] = True
                            raw = json.dumps(payload, ensure_ascii=False)
                            if send_timeout_s is not None:
                                await asyncio.wait_for(ws.send(raw), timeout=send_timeout_s)
                            else:
                                await _ws_send_bounded(raw)
                            return True

                    if send_timeout_s is not None:
                        try:
                            return await asyncio.wait_for(_locked_send(), timeout=send_timeout_s)
                        except Exception:
                            return False
                    return await _locked_send()

                async def send_json(typ, generation=None, **kw):
                    nonlocal speaking, speaking_turn_id
                    if typ == 'tts' and kw.get('state') == 'stop':
                        return await emit_tts_stop_once(
                            generation=generation,
                            interrupted=bool(kw.get('interrupted', False)),
                        )
                    async with send_lock:
                        if generation is not None and generation != active_generation:
                            return False
                        if typ == 'tts' and kw.get('state') == 'start':
                            if speaking:
                                counters['duplicate_tts_suppressed'] += 1
                                return False
                            speaking_turn_id += 1
                            stop_sent_turns.discard(speaking_turn_id)
                            speaking = True
                        await _ws_send_bounded(json.dumps(dict(type=typ, session_id=session_id, **kw), ensure_ascii=False))
                        return True

                async def send_binary(frame, generation):
                    async with send_lock:
                        if generation != active_generation:
                            return False
                        await _ws_send_bounded(frame)
                        return True

                hello_extra = {
                    'wake_greeting_enabled': bool(session_overrides.get('wake_greeting_enabled', False)),
                    'instant_connect': bool(session_instant_connect),
                }
                if session_instant_connect:
                    hello_extra['heartbeat_sec'] = self.cfg.heartbeat_seconds
                    if preconnect_requested:
                        hello_extra['preconnect'] = True
                if wake_id:
                    hello_extra['wake_id'] = wake_id
                if self.cfg.warm_standby_seconds > 0:
                    hello_extra['warm_standby_sec'] = self.cfg.warm_standby_seconds
                    hello_extra['provider_idle_sec'] = min(eff_idle_seconds, self.cfg.provider_idle_seconds)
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
                    **hello_extra,
                )
                counters['hello_tx_ms'] = round((time.monotonic() - started) * 1000, 1)
                counters['transport_ready_ms'] = counters['hello_tx_ms']

                async def enqueue_downlink(item):
                    if item[0] == active_generation:
                        await downlink_queue.put(item)
                        counters['downlink_queue_peak'] = max(
                            counters['downlink_queue_peak'], downlink_queue.qsize(),
                        )

                async def enqueue_pcm(pcm, generation):
                    if generation != active_generation:
                        return
                    pcm_buffer.extend(pcm)
                    while generation == active_generation and len(pcm_buffer) >= frame_bytes:
                        chunk = bytes(pcm_buffer[:frame_bytes])
                        del pcm_buffer[:frame_bytes]
                        await enqueue_downlink((generation, 'audio', encoder.encode(chunk)))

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
                    nonlocal active_generation, greeting_generation
                    greeting_generation = None
                    active_generation += 1
                    cancel_event.set()
                    pcm_buffer.clear()
                    tx_fragments.clear()
                    pending_sentences.clear()
                    _drain_queue(downlink_queue)
                    if emit_stop:
                        await emit_tts_stop_once(generation=None, interrupted=interrupted)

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
                    nonlocal last_activity, last_output_activity, cur_prov_in, cur_prov_out
                    drop_turn = False
                    async for kind, value in prov.events():
                        if turn_gen != active_generation:
                            if kind == 'usage':
                                cur_prov_in = max(cur_prov_in, int(value.get('promptTokenCount') or 0))
                                cur_prov_out = max(cur_prov_out, int(value.get('responseTokenCount') or 0))
                                log.info(
                                    'usage session=%s input=%s output=%s',
                                    session_id,
                                    value.get('promptTokenCount'),
                                    value.get('responseTokenCount'),
                                )
                            continue
                        last_activity = time.monotonic()
                        if kind in ('audio', 'text', 'done', 'interrupted'):
                            last_output_activity = last_activity
                        if kind in ('audio', 'text', 'done', 'interrupted') and not reauth_ready.is_set():
                            await reauth_ready.wait()
                        if not reauth_ok:
                            return
                        if drop_turn and kind in ('audio', 'text', 'done'):
                            if kind == 'done':
                                drop_turn = False
                            continue
                        if kind == 'audio':
                            if user_turn_fragments:
                                flush_transcript('user')
                            try:
                                processed = await dsp.process(value, turn_gen)
                            except DspTurnFailed:
                                report_applied()
                                if turn_gen == active_generation:
                                    flush_transcript('assistant', interrupted=True)
                                    await clear_turn_output(interrupted=True)
                                    turn_gen = active_generation
                                    drop_turn = True
                                continue
                            report_applied()
                            await enqueue_pcm(processed, turn_gen)
                        elif kind == 'text':
                            if user_turn_fragments:
                                flush_transcript('user')
                            chunk_txt = value[:1024]
                            assistant_turn_fragments.append(chunk_txt)
                            if sum(map(len, assistant_turn_fragments)) > 4096:
                                merged = ''.join(assistant_turn_fragments)[-4096:]
                                assistant_turn_fragments[:] = [merged]
                            emit_transcript('assistant', final=False)
                            tx_fragments.append(chunk_txt)
                            if sum(map(len, tx_fragments)) > 8192:
                                tx_fragments.clear()
                            for sentence in _extract_ready_sentences(tx_fragments, force=False):
                                await enqueue_downlink((turn_gen, 'sentence', sentence))
                        elif kind == 'stt':
                            chunk_stt = value[:1024]
                            user_turn_fragments.append(chunk_stt)
                            if sum(map(len, user_turn_fragments)) > 4096:
                                merged = ''.join(user_turn_fragments)[-4096:]
                                user_turn_fragments[:] = [merged]
                            emit_transcript('user', final=False)
                            await send_json('stt', text=chunk_stt)
                        elif kind == 'interrupted':
                            flush_transcript('user')
                            flush_transcript('assistant', interrupted=True)
                            counters['barge_in_count'] += 1
                            await clear_turn_output(emit_stop=True, interrupted=True)
                            turn_gen = active_generation
                            drop_turn = False
                        elif kind == 'done':
                            try:
                                tail = await dsp.flush(turn_gen)
                            except DspTurnFailed:
                                report_applied()
                                if turn_gen == active_generation:
                                    flush_transcript('assistant', interrupted=True)
                                    await clear_turn_output(interrupted=True)
                                    turn_gen = active_generation
                                continue
                            report_applied()
                            await enqueue_pcm(tail, turn_gen)
                            if turn_gen != active_generation:
                                continue
                            flush_transcript('user')
                            flush_transcript('assistant', interrupted=False)
                            if pcm_buffer:
                                if len(pcm_buffer) % 2:
                                    raise ValueError('odd final PCM sample')
                                chunk = bytes(pcm_buffer).ljust(frame_bytes, b'\x00')
                                pcm_buffer.clear()
                                pkt = encoder.encode(chunk)
                                await enqueue_downlink((turn_gen, 'audio', pkt))
                            if turn_gen != active_generation:
                                continue
                            for sentence in _extract_ready_sentences(tx_fragments, force=True):
                                await enqueue_downlink((turn_gen, 'sentence', sentence))
                            await enqueue_downlink((turn_gen, 'done', None))
                        elif kind == 'usage':
                            cur_prov_in = max(cur_prov_in, int(value.get('promptTokenCount') or 0))
                            cur_prov_out = max(cur_prov_out, int(value.get('responseTokenCount') or 0))
                            # Metrics only, never text/audio/credentials.
                            log.info(
                                'usage session=%s input=%s output=%s',
                                session_id,
                                value.get('promptTokenCount'),
                                value.get('responseTokenCount'),
                            )

                async def start_provider_bg(start_gen):
                    nonlocal provider, reader_task, provider_error, provider_started_at
                    t0 = time.monotonic()
                    prov = None
                    try:
                        prov = self._create_provider(session_overrides)
                        if hasattr(prov, 'set_listen_mode'):
                            prov.set_listen_mode(listen_mode)
                        await prov.start()
                        if start_gen != active_generation:
                            await close_provider_instance(prov)
                            return
                        # Re-apply latest listen_mode in case listen.start arrived during handshake.
                        if hasattr(prov, 'set_listen_mode'):
                            prov.set_listen_mode(listen_mode)
                        counters['setup_ms'] = round((time.monotonic() - t0) * 1000, 1)
                        if dsp_task is not None:
                            await asyncio.shield(dsp_task)
                        # Hard fresh-authorization barrier: never expose provider, ACK applied,
                        # start reader, or release user audio/greeting until fresh /authorize succeeds.
                        if not reauth_ready.is_set():
                            await reauth_ready.wait()
                        if not reauth_ok or start_gen != active_generation:
                            await close_provider_instance(prov)
                            return
                        provider = prov
                        provider_started_at = time.monotonic()
                        counters['provider_sessions'] += 1
                        counters['provider_ready_ms'] = round((provider_started_at - t0) * 1000, 1)
                        report_applied()
                        reader_task = asyncio.create_task(run_reader(prov, start_gen))
                        provider_ready.set()
                    except asyncio.CancelledError:
                        if provider is not prov:
                            await close_provider_instance(prov)
                        raise
                    except Exception as exc:
                        if provider is not prov:
                            await close_provider_instance(prov)
                        provider_error = exc
                        provider_ready.set()

                def ensure_provider_starting():
                    nonlocal provider_task
                    if provider is None and provider_task is None:
                        provider_ready.clear()
                        provider_task = asyncio.create_task(
                            start_provider_bg(active_generation)
                        )

                def _put_upstream_bounded(item):
                    """Non-blocking bounded enqueue: drop oldest audio frame on saturation; never drop control."""
                    try:
                        upstream_queue.put_nowait(item)
                        return True
                    except asyncio.QueueFull:
                        kept = []
                        dropped_audio = False
                        while True:
                            try:
                                existing = upstream_queue.get_nowait()
                            except asyncio.QueueEmpty:
                                break
                            if not dropped_audio and existing[0] == 'audio':
                                dropped_audio = True
                                counters['upstream_dropped'] += 1
                                continue
                            kept.append(existing)
                        if not dropped_audio and item[0] == 'audio':
                            counters['upstream_dropped'] += 1
                            for k in kept:
                                try:
                                    upstream_queue.put_nowait(k)
                                except asyncio.QueueFull:
                                    break
                            return False
                        for k in kept:
                            try:
                                upstream_queue.put_nowait(k)
                            except asyncio.QueueFull:
                                break
                        try:
                            upstream_queue.put_nowait(item)
                            return True
                        except asyncio.QueueFull:
                            counters['upstream_dropped'] += 1
                            return False

                async def upstream_sender():
                    nonlocal greeting_generation
                    nonlocal pending_end
                    while True:
                        item = await upstream_queue.get()
                        kind, payload = item
                        if not provider_ready.is_set():
                            await provider_ready.wait()
                        if not reauth_ready.is_set():
                            await reauth_ready.wait()
                        if not reauth_ok:
                            continue
                        if provider_error is not None:
                            raise provider_error
                        if provider is None:
                            continue
                        if kind == 'greeting':
                            if not session_overrides.get('wake_greeting_enabled', False):
                                continue
                            g_wake_word, g_wake_id = payload
                            if user_speech_active or user_turn_fragments or speaking or greeting_generation is not None:
                                counters['greeting_suppressed'] += 1
                                log.info(
                                    'session=%s wake greeting suppressed wake_id=%s (speech=%s speaking=%s peak_rms=%.0f max_streak=%d)',
                                    session_id, g_wake_id, user_speech_active, speaking, wake_peak_rms, wake_max_streak,
                                )
                                # Preserve early user speech frames so first utterance is never lost.
                                while preroll:
                                    chunk = preroll.popleft()
                                    try:
                                        await asyncio.wait_for(
                                            provider.audio(chunk),
                                            timeout=self.cfg.provider_send_timeout_s,
                                        )
                                    except TimeoutError:
                                        raise ProviderError('provider_send_timeout') from None
                                continue
                            # Confirmed silent wake: discard stale Connecting silence/chime preroll
                            # so it cannot trigger Gemini Live server VAD before the greeting.
                            preroll.clear()
                            if hasattr(provider, 'trigger_wake_greeting'):
                                greeting_generation = active_generation
                                try:
                                    await asyncio.wait_for(
                                        provider.trigger_wake_greeting(g_wake_word, g_wake_id),
                                        timeout=self.cfg.provider_send_timeout_s,
                                    )
                                    counters['greeting_triggered'] += 1
                                    log.info(
                                        'session=%s wake greeting triggered wake_id=%s (peak_rms=%.0f max_streak=%d)',
                                        session_id, g_wake_id, wake_peak_rms, wake_max_streak,
                                    )
                                except TimeoutError:
                                    raise ProviderError('provider_send_timeout') from None
                            continue
                        while preroll:
                            chunk = preroll.popleft()
                            try:
                                await asyncio.wait_for(
                                    provider.audio(chunk),
                                    timeout=self.cfg.provider_send_timeout_s,
                                )
                            except TimeoutError:
                                raise ProviderError('provider_send_timeout') from None
                        if kind == 'ensure':
                            if pending_end:
                                pending_end = False
                                try:
                                    await asyncio.wait_for(
                                        provider.end(),
                                        timeout=self.cfg.provider_send_timeout_s,
                                    )
                                except TimeoutError:
                                    raise ProviderError('provider_send_timeout') from None
                            continue
                        elif kind == 'audio':
                            try:
                                await asyncio.wait_for(
                                    provider.audio(payload),
                                    timeout=self.cfg.provider_send_timeout_s,
                                )
                            except TimeoutError:
                                raise ProviderError('provider_send_timeout') from None
                        elif kind == 'end':
                            pending_end = False
                            try:
                                await asyncio.wait_for(
                                    provider.end(),
                                    timeout=self.cfg.provider_send_timeout_s,
                                )
                            except TimeoutError:
                                raise ProviderError('provider_send_timeout') from None

                async def interrupt_greeting():
                    nonlocal provider, reader_task, pending_end
                    counters['barge_in_count'] += 1
                    flush_transcript('assistant', interrupted=True)
                    await clear_turn_output(interrupted=True)
                    pending_end = False
                    if getattr(provider, 'recreate_on_cancel', False):
                        fold_provider_usage()
                        previous, provider = provider, None
                        await stop_provider_tasks(cancel_upstream_queue=True)
                        await close_provider_instance(previous)
                    else:
                        _drain_queue(upstream_queue)
                        if reader_task is not None:
                            reader_task.cancel()
                            await asyncio.gather(reader_task, return_exceptions=True)
                        if provider is not None:
                            if hasattr(provider, 'cancel_turn'):
                                await asyncio.wait_for(provider.cancel_turn(), timeout=2.0)
                            reader_task = asyncio.create_task(run_reader(provider, active_generation))

                async def flush_preroll_if_ready():
                    nonlocal pending_end
                    if not provider_ready.is_set() or provider_error is not None or provider is None:
                        return
                    while preroll:
                        pcm_chunk = preroll.popleft()
                        _put_upstream_bounded(('audio', pcm_chunk))
                    if pending_end:
                        pending_end = False
                        _put_upstream_bounded(('end', None))

                async def downlink_sender():
                    nonlocal speaking, timestamp, last_activity, last_output_activity, greeting_generation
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
                                if not await send_json('tts', state='start', generation=gen):
                                    continue
                                last_activity = time.monotonic()
                                while pending_sentences and gen == active_generation:
                                    await send_json('tts', state='sentence_start', text=pending_sentences.popleft(), generation=gen)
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
                            if not await send_binary(pack_frame(version, payload, timestamp), gen):
                                continue
                            timestamp += duration
                            sent_at = time.monotonic()
                            if counters['first_tx_audio_ms'] is None:
                                counters['first_tx_audio_ms'] = round((sent_at - started) * 1000, 1)
                            if speech_end_at > 0.0 and counters['speech_end_to_first_audio_ms'] is None:
                                counters['speech_end_to_first_audio_ms'] = round((sent_at - speech_end_at) * 1000, 1)
                            if counters['greeting_triggered'] > 0 and counters['greeting_first_audio_ms'] is None:
                                counters['greeting_first_audio_ms'] = round((sent_at - started) * 1000, 1)
                            last_sent_at = sent_at
                            last_activity = sent_at
                            last_output_activity = sent_at
                            if self.cfg.pacing_enabled:
                                next_send = (next_send if next_send is not None else sent_at) + frame_s
                            counters['output_bytes'] += frame_bytes
                            counters['output_frames'] += 1
                        elif kind == 'sentence':
                            if speaking:
                                await send_json('tts', state='sentence_start', text=payload, generation=gen)
                            else:
                                pending_sentences.append(payload)
                        elif kind == 'done':
                            while pending_sentences and speaking and gen == active_generation:
                                await send_json('tts', state='sentence_start', text=pending_sentences.popleft(), generation=gen)
                            if speaking and gen == active_generation:
                                next_send = None
                                last_sent_at = None
                                last_activity = time.monotonic()
                                await send_json('tts', state='stop', generation=gen)
                            if greeting_generation == gen:
                                greeting_generation = None

                async def enter_warm_standby():
                    nonlocal provider, standby_mode, standby_started_at, provider_started_at, seg_provider_active_ms
                    nonlocal active_dialogue_started_at, speech_end_at, last_user_rx_at
                    nonlocal reauth_task, reauth_ok
                    nonlocal user_speech_active, speech_frame_streak, loud_frame_streak, wake_peak_rms, wake_max_streak
                    if reauth_task is not None and not reauth_task.done():
                        reauth_task.cancel()
                        await asyncio.gather(reauth_task, return_exceptions=True)
                    reauth_task = None
                    reauth_ok = True
                    reauth_ready.set()
                    if provider_started_at > 0.0:
                        active_delta = (time.monotonic() - provider_started_at) * 1000
                        counters['provider_active_ms'] = round(
                            counters['provider_active_ms'] + active_delta, 1,
                        )
                        seg_provider_active_ms += active_delta
                        provider_started_at = 0.0
                    fold_provider_usage()
                    old_prov = provider
                    provider = None
                    await stop_provider_tasks(cancel_upstream_queue=True)
                    await close_provider_instance(old_prov)
                    if session_instant_connect:
                        await report_active_usage_segment('standby_idle')
                        if not move_to_idle_slot():
                            close_reason = 'idle_capacity_full'
                            await _ws_close_bounded(1000, 'idle capacity full')
                            return
                    active_dialogue_started_at = 0.0
                    active_resume_wake_id = ''
                    speech_end_at = 0.0
                    last_user_rx_at = 0.0
                    standby_mode = True
                    standby_started_at = time.monotonic()
                    user_speech_active = False
                    speech_frame_streak = 0
                    loud_frame_streak = 0
                    wake_peak_rms = 0.0
                    wake_max_streak = 0
                    counters['provider_idle_closed'] += 1
                    await send_json('session', state='standby')
                    log.info('session=%s entered warm standby (provider closed)', session_id)

                async def run_resume_reauth(resume_gen, resume_auth_sid):
                    nonlocal reauth_ok, close_reason, provider, auth_snapshot_session_id, last_ack_state
                    t_auth = time.monotonic()
                    try:
                        st, body = await self._control_post(
                            '/api/internal/voice-gateway/authorize',
                            {
                                'token': auth_token,
                                'device_id': auth_logical_id,
                                'hw_id': auth_hw_id,
                                'snapshot_version': 1,
                                'session_id': resume_auth_sid,
                            },
                            timeout=4.0,
                        )
                        counters['reauth_ms'] = round((time.monotonic() - t_auth) * 1000, 1)
                        if resume_gen != active_generation:
                            return
                        if st != 200 or not body.get('allowed'):
                            self._evict_cached_auth(verified_device_id)
                            reason = str(body.get('reason') or 'denied')[:48]
                            log.warning('session=%s reauth denied status=%s reason=%s', session_id, st, reason)
                            close_reason = reason
                            reauth_ok = False
                            reauth_ready.set()
                            old_prov = provider
                            provider = None
                            await stop_provider_tasks(cancel_upstream_queue=True)
                            await close_provider_instance(old_prov)
                            close_code = 1008 if st in (400, 401, 403) else 1013
                            await _ws_close_bounded(close_code, reason)
                            return
                        new_cfg = dict(body.get('config') or {})
                        new_snap = body.get('snapshot')
                        changed = False
                        if isinstance(new_snap, dict) and new_snap.get('schema_version') == 1:
                            old_epoch = session_snapshot.get('ownership_epoch') if session_snapshot else None
                            old_dsp = session_snapshot.get('dsp_profile') if session_snapshot else None
                            if (
                                (old_epoch is not None and new_snap.get('ownership_epoch') != old_epoch)
                                or (old_dsp is not None and new_snap.get('dsp_profile') != old_dsp)
                                or new_snap.get('voice') != session_overrides.get('voice')
                                or new_snap.get('model') != session_overrides.get('model')
                                or new_snap.get('language') != session_overrides.get('language')
                            ):
                                changed = True
                        else:
                            for key in ('voice', 'model', 'language', 'preset'):
                                if key in new_cfg and str(new_cfg.get(key) or '') != str(session_overrides.get(key) or ''):
                                    changed = True
                                    break
                        if changed:
                            self._evict_cached_auth(verified_device_id)
                            close_reason = 'config_changed'
                            reauth_ok = False
                            reauth_ready.set()
                            old_prov = provider
                            provider = None
                            await stop_provider_tasks(cancel_upstream_queue=True)
                            await close_provider_instance(old_prov)
                            await _ws_close_bounded(1008, 'config_changed')
                            return
                        self._store_cached_auth(verified_device_id, verified_ver, body)
                        prev_greet_enabled = bool(session_overrides.get('wake_greeting_enabled', False))
                        apply_auth_policy(
                            new_cfg,
                            body.get('remaining_device_sec', self.cfg.max_seconds),
                            body.get('remaining_fleet_sec', self.cfg.max_seconds),
                            new_snap,
                        )
                        new_greet_enabled = bool(session_overrides.get('wake_greeting_enabled', False))
                        auth_snapshot_session_id = resume_auth_sid
                        last_ack_state = None
                        reauth_ok = True
                        reauth_ready.set()
                        if new_greet_enabled != prev_greet_enabled and not standby_mode:
                            extra_sync = {
                                'wake_greeting_enabled': new_greet_enabled,
                                'instant_connect': True,
                            }
                            if active_resume_wake_id:
                                extra_sync['wake_id'] = active_resume_wake_id
                            await send_json('session', state='resumed', **extra_sync)
                        if last_rem_dev_sec > 0 and last_rem_fleet_sec > 0 and not standby_mode:
                            # Handle OFF->ON toggle during warm standby on the very first wake:
                            # firmware skipped listen.detect using its cached false flag.
                            if (
                                not prev_greet_enabled
                                and new_greet_enabled
                                and active_resume_wake_id
                                and active_resume_wake_id not in seen_wake_ids
                            ):
                                seen_wake_ids.add(active_resume_wake_id)
                                seen_wake_order.append(active_resume_wake_id)
                                while len(seen_wake_order) > 32:
                                    seen_wake_ids.discard(seen_wake_order.popleft())
                                if user_speech_active or user_turn_fragments or speaking or greeting_generation is not None:
                                    counters['greeting_suppressed'] += 1
                                    log.info(
                                        'session=%s warm_resume OFF->ON wake_id=%s suppressed_early (speech=%s speaking=%s peak_rms=%.0f max_streak=%d)',
                                        session_id, active_resume_wake_id, user_speech_active, speaking, wake_peak_rms, wake_max_streak,
                                    )
                                else:
                                    ensure_provider_starting()
                                    if not provider_ready.is_set() and not pending_end:
                                        kept_u = []
                                        while True:
                                            try:
                                                ex_u = upstream_queue.get_nowait()
                                            except asyncio.QueueEmpty:
                                                break
                                            if ex_u[0] != 'ensure':
                                                kept_u.append(ex_u)
                                        for ex_u in kept_u:
                                            try:
                                                upstream_queue.put_nowait(ex_u)
                                            except asyncio.QueueFull:
                                                break
                                    _put_upstream_bounded(('greeting', ('Nemo', active_resume_wake_id)))
                            else:
                                ensure_provider_starting()
                    except asyncio.CancelledError:
                        raise
                    except Exception:
                        counters['reauth_ms'] = round((time.monotonic() - t_auth) * 1000, 1)
                        close_reason = 'control_unreachable'
                        reauth_ok = False
                        reauth_ready.set()
                        old_prov = provider
                        provider = None
                        await stop_provider_tasks(cancel_upstream_queue=True)
                        await close_provider_instance(old_prov)
                        await _ws_close_bounded(1013, 'control_unreachable')

                async def resume_from_standby(resume_wake_id=''):
                    nonlocal standby_mode, standby_started_at, active_dialogue_started_at
                    nonlocal user_speech_active, speech_frame_streak, loud_frame_streak, wake_peak_rms, wake_max_streak
                    nonlocal close_reason, wake_id, last_activity, speech_end_at, last_user_rx_at
                    nonlocal reauth_ok, reauth_task, active_resume_wake_id, auth_snapshot_session_id, last_ack_state
                    clean_resume_id = resume_wake_id if (resume_wake_id and _WAKE_ID_RE.match(resume_wake_id)) else ''
                    if not standby_mode:
                        # Idempotent duplicate session.resume handling while active: never spawn a
                        # second reauth_task or provider, and never double-count warm_ws_reused.
                        if session_instant_connect and clean_resume_id and clean_resume_id == active_resume_wake_id:
                            extra = {
                                'wake_greeting_enabled': bool(session_overrides.get('wake_greeting_enabled', False)),
                                'instant_connect': True,
                                'wake_id': wake_id,
                            }
                            await send_json('session', state='resumed', **extra)
                        return True
                    t_resume = time.monotonic()
                    if session_instant_connect:
                        if not try_acquire_active_slot():
                            close_reason = 'pilot_busy'
                            await _ws_close_bounded(1013, 'pilot busy')
                            return False
                        if standby_started_at > 0.0:
                            counters['ws_standby_ms'] = round(
                                counters['ws_standby_ms'] + (t_resume - standby_started_at) * 1000, 1,
                            )
                            standby_started_at = 0.0
                        standby_mode = False
                        active_dialogue_started_at = t_resume
                        last_activity = t_resume
                        speech_end_at = 0.0
                        last_user_rx_at = 0.0
                        counters['speech_end_to_first_audio_ms'] = None
                        user_speech_active = False
                        speech_frame_streak = 0
                        loud_frame_streak = 0
                        wake_peak_rms = 0.0
                        wake_max_streak = 0
                        counters['warm_ws_reused'] += 1
                        if clean_resume_id:
                            wake_id = clean_resume_id
                            counters['wake_id'] = wake_id
                        active_resume_wake_id = wake_id
                        # Send session.resumed immediately (<5ms) so device unblocks capture/ready
                        # while /authorize and provider TLS/setup run concurrently behind reauth_ready.
                        extra = {
                            'wake_greeting_enabled': bool(session_overrides.get('wake_greeting_enabled', False)),
                            'instant_connect': True,
                        }
                        if wake_id:
                            extra['wake_id'] = wake_id
                        await send_json('session', state='resumed', **extra)
                        counters['transport_ready_ms'] = round((time.monotonic() - t_resume) * 1000, 1)
                        if self.cfg.control_url:
                            reauth_ok = False
                            reauth_ready.clear()
                            if reauth_task is not None and not reauth_task.done():
                                reauth_task.cancel()
                            resume_auth_sid = uuid.uuid4().hex
                            reauth_task = asyncio.create_task(run_resume_reauth(active_generation, resume_auth_sid))
                        else:
                            reauth_ok = True
                            reauth_ready.set()
                        if not self.cfg.control_url or (
                            control_authorized and last_rem_dev_sec > 0 and last_rem_fleet_sec > 0
                        ):
                            ensure_provider_starting()
                        return True
                    if self.cfg.control_url:
                        resume_auth_sid = uuid.uuid4().hex
                        st, body = await self._control_post(
                            '/api/internal/voice-gateway/authorize',
                            {
                                'token': auth_token,
                                'device_id': auth_logical_id,
                                'hw_id': auth_hw_id,
                                'snapshot_version': 1,
                                'session_id': resume_auth_sid,
                            },
                            timeout=4.0,
                        )
                        counters['reauth_ms'] = round((time.monotonic() - t_resume) * 1000, 1)
                        if st != 200 or not body.get('allowed'):
                            self._evict_cached_auth(verified_device_id)
                            reason = str(body.get('reason') or 'denied')[:48]
                            log.warning('session=%s reauth denied status=%s reason=%s', session_id, st, reason)
                            close_reason = reason
                            close_code = 1008 if st in (400, 401, 403) else 1013
                            await _ws_close_bounded(close_code, reason)
                            return False
                        new_cfg = dict(body.get('config') or {})
                        new_snap = body.get('snapshot')
                        if isinstance(new_snap, dict) and new_snap.get('schema_version') == 1:
                            old_epoch = session_snapshot.get('ownership_epoch') if session_snapshot else None
                            old_dsp = session_snapshot.get('dsp_profile') if session_snapshot else None
                            if (
                                (old_epoch is not None and new_snap.get('ownership_epoch') != old_epoch)
                                or (old_dsp is not None and new_snap.get('dsp_profile') != old_dsp)
                                or new_snap.get('voice') != session_overrides.get('voice')
                                or new_snap.get('model') != session_overrides.get('model')
                                or new_snap.get('language') != session_overrides.get('language')
                            ):
                                self._evict_cached_auth(verified_device_id)
                                close_reason = 'config_changed'
                                await _ws_close_bounded(1008, 'config_changed')
                                return False
                        else:
                            for key in ('voice', 'model', 'language', 'preset'):
                                if key in new_cfg and str(new_cfg.get(key) or '') != str(session_overrides.get(key) or ''):
                                    self._evict_cached_auth(verified_device_id)
                                    close_reason = 'config_changed'
                                    await _ws_close_bounded(1008, 'config_changed')
                                    return False
                        self._store_cached_auth(verified_device_id, verified_ver, body)
                        apply_auth_policy(
                            new_cfg,
                            body.get('remaining_device_sec', self.cfg.max_seconds),
                            body.get('remaining_fleet_sec', self.cfg.max_seconds),
                            new_snap,
                        )
                        auth_snapshot_session_id = resume_auth_sid
                        last_ack_state = None
                    if standby_started_at > 0.0:
                        counters['ws_standby_ms'] = round(
                            counters['ws_standby_ms'] + (time.monotonic() - standby_started_at) * 1000, 1,
                        )
                        standby_started_at = 0.0
                    standby_mode = False
                    last_activity = time.monotonic()
                    user_speech_active = False
                    speech_frame_streak = 0
                    loud_frame_streak = 0
                    wake_peak_rms = 0.0
                    wake_max_streak = 0
                    counters['warm_ws_reused'] += 1
                    if resume_wake_id and _WAKE_ID_RE.match(resume_wake_id):
                        wake_id = resume_wake_id
                        counters['wake_id'] = wake_id
                    ensure_provider_starting()
                    extra = {'wake_greeting_enabled': bool(session_overrides.get('wake_greeting_enabled', False))}
                    if wake_id:
                        extra['wake_id'] = wake_id
                    await send_json('session', state='resumed', **extra)
                    counters['transport_ready_ms'] = round((time.monotonic() - t_resume) * 1000, 1)
                    return True

                with Codec(16000, False) as decoder, Codec(24000, True) as encoder:
                    upstream_task = asyncio.create_task(upstream_sender())
                    downlink_task = asyncio.create_task(downlink_sender())
                    if preconnect_requested:
                        # Lightweight idle control channel: zero Gemini session, zero idle billing.
                        standby_mode = True
                        standby_started_at = time.monotonic()
                        counters['preconnect_mode'] = True
                    else:
                        active_dialogue_started_at = time.monotonic()
                        # Pre-warm upstream provider immediately after sending hello so TLS/setup
                        # overlaps with the client's listen.start and initial speech frames.
                        ensure_provider_starting()

                    while True:
                        for bg in (reader_task, upstream_task, downlink_task):
                            if bg is not None and bg.done():
                                bg.result()
                        if provider_error is not None and listen_started and reauth_ok:
                            raise provider_error
                        now_loop = time.monotonic()
                        if (
                            not session_instant_connect
                            and (now_loop - started) >= eff_max_seconds
                        ):
                            raise _MaxDurationExpired()
                        if (
                            session_instant_connect
                            and not standby_mode
                            and active_dialogue_started_at > 0.0
                            and (now_loop - active_dialogue_started_at) >= eff_max_seconds
                        ):
                            log.info('session=%s active dialogue limit %.1fs reached; entering standby',
                                     session_id, now_loop - active_dialogue_started_at)
                            await enter_warm_standby()
                        if (
                            speaking
                            and downlink_queue.empty()
                            and (now_loop - last_output_activity) > self.cfg.speaking_stall_seconds
                        ):
                            counters['mid_speech_stalls'] += 1
                            stalled_for = now_loop - last_output_activity
                            log.warning(
                                'session=%s mid-speech provider stall after %.1fs without turn_complete (count=%d); recovering',
                                session_id,
                                stalled_for,
                                counters['mid_speech_stalls'],
                            )
                            flush_transcript('user')
                            flush_transcript('assistant', interrupted=True)
                            await clear_turn_output(emit_stop=True, interrupted=True)
                            last_output_activity = time.monotonic()
                            last_activity = last_output_activity
                            pending_end = False
                            preroll.clear()
                            _drain_queue(upstream_queue)
                            if counters['mid_speech_stalls'] >= 2:
                                close_reason = 'provider_stall'
                                await ws.close(1011, 'provider stalled')
                                break
                            if provider is not None:
                                if getattr(provider, 'recreate_on_cancel', False):
                                    fold_provider_usage()
                                    old_prov = provider
                                    provider = None
                                    await stop_provider_tasks(cancel_upstream_queue=True)
                                    await close_provider_instance(old_prov)
                                    ensure_provider_starting()
                                else:
                                    if hasattr(provider, 'cancel_turn'):
                                        try:
                                            await asyncio.wait_for(provider.cancel_turn(), timeout=2.0)
                                        except Exception:
                                            log.warning('provider cancel_turn timed out/failed session=%s', session_id)
                                    if reader_task is not None:
                                        reader_task.cancel()
                                        await asyncio.gather(reader_task, return_exceptions=True)
                                        reader_task = asyncio.create_task(
                                            run_reader(provider, active_generation)
                                        )
                        if (
                            not speaking
                            and greeting_generation is None
                            and downlink_queue.empty()
                            and self.cfg.warm_standby_seconds > 0
                            and not standby_mode
                            and (provider is not None or provider_task is not None)
                            and now_loop - last_activity > min(eff_idle_seconds, self.cfg.provider_idle_seconds)
                        ):
                            # Close paid upstream provider immediately on idle while keeping
                            # only the lightweight authenticated device WS open for short standby.
                            await enter_warm_standby()
                        if (
                            not speaking
                            and not session_instant_connect
                            and downlink_queue.empty()
                            and now_loop - last_activity > (eff_idle_seconds + self.cfg.warm_standby_seconds)
                        ):
                            close_reason = 'idle_timeout'
                            log.info(
                                'session=%s idle timeout after %.1fs without dialogue',
                                session_id,
                                time.monotonic() - last_activity,
                            )
                            await _ws_close_bounded(1000, 'idle timeout')
                            break
                        try:
                            event = await asyncio.wait_for(ws.recv(), 0.25)
                        except TimeoutError:
                            continue
                        if isinstance(event, bytes):
                            if standby_mode:
                                # Ignore stale in-flight binary frames while in warm standby;
                                # only explicit session.resume / listen.start / listen.detect wakes.
                                continue
                            listen_started = True
                            pcm = decoder.decode(unpack_frame(version, event))
                            if counters['first_rx_audio_ms'] is None:
                                counters['first_rx_audio_ms'] = round((time.monotonic() - started) * 1000, 1)
                            frame_rms = _pcm_rms(pcm)
                            wake_peak_rms = max(wake_peak_rms, frame_rms)
                            # Calibrated against real DB-001 58% wake_ack chimes (218..305 RMS, streak=0)
                            # vs quiet Vietnamese speech (953..2338 RMS, streak>=4 at afplay -v 0.45..0.65).
                            if frame_rms >= 550.0:
                                speech_frame_streak += 1
                            else:
                                speech_frame_streak = 0
                            if frame_rms >= 3200.0:
                                loud_frame_streak += 1
                            else:
                                loud_frame_streak = 0
                            wake_max_streak = max(wake_max_streak, speech_frame_streak)
                            if frame_rms >= 3800.0 or loud_frame_streak >= 2 or speech_frame_streak >= 4:
                                user_speech_active = True
                                last_user_rx_at = time.monotonic()
                                if greeting_generation == active_generation:
                                    log.info(
                                        'session=%s interrupting active wake greeting (rms=%.0f streak=%d loud_streak=%d peak_rms=%.0f)',
                                        session_id, frame_rms, speech_frame_streak, loud_frame_streak, wake_peak_rms,
                                    )
                                    await interrupt_greeting()
                            counters['input_bytes'] += len(pcm)
                            counters['input_frames'] += 1
                            ensure_provider_starting()
                            if not provider_ready.is_set():
                                if len(preroll) >= self.cfg.preroll_max_frames:
                                    preroll.popleft()
                                    counters['preroll_dropped'] += 1
                                preroll.append(pcm)
                                if upstream_queue.empty():
                                    _put_upstream_bounded(('ensure', None))
                            else:
                                if provider_error is not None:
                                    raise provider_error
                                await flush_preroll_if_ready()
                                _put_upstream_bounded(('audio', pcm))
                        else:
                            msg = json.loads(event)
                            if msg.get('session_id', session_id) != session_id:
                                raise ValueError('wrong session')
                            typ, state = msg.get('type'), msg.get('state')
                            if typ in ('listen', 'abort'):
                                last_activity = time.monotonic()
                            if typ == 'session' and state == 'ping':
                                counters['idle_pings_rx'] += 1
                                log.info('session=%s idle ping #%d -> pong', session_id, counters['idle_pings_rx'])
                                await send_json('session', state='pong')
                                continue
                            if typ == 'session' and state == 'resume':
                                last_activity = time.monotonic()
                                r_wake_id = str(msg.get('wake_id') or '').strip()
                                if not await resume_from_standby(r_wake_id):
                                    break
                                continue
                            if typ == 'listen' and state == 'standby':
                                if (
                                    (self.cfg.warm_standby_seconds > 0 or session_instant_connect)
                                    and not standby_mode
                                    and not speaking
                                    and downlink_queue.empty()
                                ):
                                    last_activity = time.monotonic()
                                    await enter_warm_standby()
                                continue
                            if typ == 'listen' and state == 'start':
                                if standby_mode:
                                    if not await resume_from_standby():
                                        break
                                listen_started = True
                                listen_mode = msg.get('mode', listen_mode)
                                if provider is not None and hasattr(provider, 'set_listen_mode'):
                                    provider.set_listen_mode(listen_mode)
                                if provider_error is not None:
                                    raise provider_error
                                ensure_provider_starting()
                            elif typ == 'listen' and state == 'detect':
                                raw_w = str(msg.get('wake_id') or wake_id or f'{session_id}_wake').strip()
                                detect_wake_id = raw_w if _WAKE_ID_RE.match(raw_w) else f'{session_id}_wake'
                                detect_word = str(msg.get('text') or 'Nemo')[:64]
                                want_greeting = msg.get('greeting', True) is not False
                                if not want_greeting:
                                    continue
                                if reauth_ready.is_set() and not session_overrides.get('wake_greeting_enabled', False):
                                    continue
                                if detect_wake_id in seen_wake_ids:
                                    counters['greeting_deduped'] += 1
                                    continue
                                seen_wake_ids.add(detect_wake_id)
                                seen_wake_order.append(detect_wake_id)
                                while len(seen_wake_order) > 32:
                                    seen_wake_ids.discard(seen_wake_order.popleft())
                                if user_speech_active or user_turn_fragments or speaking or greeting_generation is not None:
                                    counters['greeting_suppressed'] += 1
                                    log.info(
                                        'session=%s listen.detect wake_id=%s suppressed_early (speech=%s speaking=%s peak_rms=%.0f max_streak=%d)',
                                        session_id, detect_wake_id, user_speech_active, speaking, wake_peak_rms, wake_max_streak,
                                    )
                                    continue
                                if standby_mode:
                                    if not await resume_from_standby(detect_wake_id):
                                        break
                                wake_id = detect_wake_id
                                wake_peak_rms = 0.0
                                wake_max_streak = 0
                                counters['wake_id'] = wake_id
                                listen_started = True
                                ensure_provider_starting()
                                if not provider_ready.is_set() and not pending_end:
                                    # Drop placeholder ('ensure', None) so ('greeting', ...) runs
                                    # before stale Connecting preroll is flushed to Gemini VAD.
                                    kept_u = []
                                    while True:
                                        try:
                                            ex_u = upstream_queue.get_nowait()
                                        except asyncio.QueueEmpty:
                                            break
                                        if ex_u[0] != 'ensure':
                                            kept_u.append(ex_u)
                                    for ex_u in kept_u:
                                        try:
                                            upstream_queue.put_nowait(ex_u)
                                        except asyncio.QueueFull:
                                            break
                                _put_upstream_bounded(('greeting', (detect_word, detect_wake_id)))
                            elif typ == 'listen' and state == 'stop':
                                speech_end_at = time.monotonic() if last_user_rx_at == 0.0 else max(last_user_rx_at, time.monotonic())
                                user_speech_active = False
                                speech_frame_streak = 0
                                loud_frame_streak = 0
                                wake_peak_rms = 0.0
                                wake_max_streak = 0
                                if provider_ready.is_set() and provider is not None:
                                    await flush_preroll_if_ready()
                                    _put_upstream_bounded(('end', None))
                                elif provider_task is not None:
                                    pending_end = True
                                    if upstream_queue.empty():
                                        _put_upstream_bounded(('ensure', None))
                            elif typ == 'abort':
                                user_speech_active = False
                                speech_frame_streak = 0
                                loud_frame_streak = 0
                                wake_peak_rms = 0.0
                                wake_max_streak = 0
                                flush_transcript('user')
                                flush_transcript('assistant', interrupted=True)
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
                                        fold_provider_usage()
                                        old_prov = provider
                                        provider = None
                                        await stop_provider_tasks(cancel_upstream_queue=True)
                                        await close_provider_instance(old_prov)
                                        # Pre-warm next upstream session immediately after barge-in.
                                        ensure_provider_starting()
                                    else:
                                        if hasattr(provider, 'cancel_turn'):
                                            try:
                                                await asyncio.wait_for(provider.cancel_turn(), timeout=2.0)
                                            except Exception:
                                                log.warning('provider cancel_turn timed out/failed session=%s', session_id)
                                        if reader_task is not None:
                                            reader_task.cancel()
                                            await asyncio.gather(reader_task, return_exceptions=True)
                                            reader_task = asyncio.create_task(
                                                run_reader(provider, active_generation)
                                            )
                                elif provider_task is not None:
                                    await stop_provider_tasks(cancel_upstream_queue=True)
        except _MaxDurationExpired:
            close_reason = 'max_duration'
            await _ws_close_bounded(1000, 'pilot time limit')
        except TimeoutError:
            if counters['hello_rx_ms'] is None:
                close_reason = 'hello_timeout'
                log.warning('session %s timed out waiting for client hello', session_id)
            else:
                close_reason = 'timeout'
                log.warning('session %s timed out before dialogue limit', session_id)
            await _ws_close_bounded(1011, close_reason)
        except ProviderError as exc:
            close_reason = exc.code
            log.warning('session %s provider error: %s', session_id, exc.code)
            await emit_tts_stop_once(interrupted=True, send_timeout_s=0.5)
            await _ws_close_bounded(1011, exc.code[:48])
        except ConnectionClosedOK:
            pass
        except ConnectionClosedError as exc:
            if close_reason == 'client_close':
                if 'keepalive ping timeout' in str(exc).lower():
                    close_reason = 'ping_timeout'
                else:
                    code = exc.rcvd.code if exc.rcvd else 1006
                    close_reason = f'ws_err_{code}'
            log.warning('session %s closed abnormally: %s', session_id, close_reason)
        except asyncio.CancelledError:
            pass
        except Exception as exc:
            close_reason = type(exc).__name__
            # Do not leak API URLs, keys, transcript or raw provider payload.
            log.warning('session %s failed: %s', session_id, type(exc).__name__)
            await _ws_close_bounded(1011, 'gateway error')
        finally:
            abnormal_exit = bool(speaking or close_reason not in ('client_close', 'idle_timeout'))
            flush_transcript('user')
            flush_transcript('assistant', interrupted=abnormal_exit)
            if emit_tts_stop_once is not None and close_reason != 'downlink_send_timeout':
                await emit_tts_stop_once(interrupted=True, send_timeout_s=0.5)
            for t in (reauth_task, revalidate_task, provider_task, reader_task, upstream_task, downlink_task, dsp_task):
                if t is not None:
                    t.cancel()
            bg_tasks = [t for t in (reauth_task, revalidate_task, provider_task, reader_task, upstream_task, downlink_task, dsp_task) if t is not None]
            if bg_tasks:
                await asyncio.gather(*bg_tasks, return_exceptions=True)
            if ack_tasks:
                await asyncio.gather(*ack_tasks, return_exceptions=True)
            if dsp is not None:
                await dsp.close()
                if 'dsp_profile' in counters:
                    counters['dsp_degraded'] = dsp.failed
                    counters['dsp_limited_samples'] = dsp.limited_samples
            if transcript_task is not None:
                if transcript_queue.full():
                    kept = []
                    dropped_partial = False
                    while True:
                        try:
                            existing = transcript_queue.get_nowait()
                        except asyncio.QueueEmpty:
                            break
                        if not dropped_partial and isinstance(existing, dict) and existing.get('final') is False:
                            dropped_partial = True
                            continue
                        kept.append(existing)
                    if not dropped_partial and kept:
                        # Prefer keeping the newest final transcript over the oldest non-critical item.
                        kept.pop(0)
                    for k in kept:
                        try:
                            transcript_queue.put_nowait(k)
                        except asyncio.QueueFull:
                            break
                try:
                    transcript_queue.put_nowait(None)
                except asyncio.QueueFull:
                    pass
                try:
                    await asyncio.wait_for(
                        transcript_task,
                        timeout=self.cfg.final_transcript_drain_timeout_s,
                    )
                except Exception:
                    transcript_task.cancel()
                    await asyncio.gather(transcript_task, return_exceptions=True)
            if provider is not None:
                try:
                    await asyncio.wait_for(provider.close(), 3)
                except Exception:
                    log.warning('provider close failed')
            if provider_started_at > 0.0:
                active_delta = (time.monotonic() - provider_started_at) * 1000
                counters['provider_active_ms'] = round(
                    counters['provider_active_ms'] + active_delta, 1,
                )
                seg_provider_active_ms += active_delta
                provider_started_at = 0.0
            if standby_started_at > 0.0:
                counters['ws_standby_ms'] = round(
                    counters['ws_standby_ms'] + (time.monotonic() - standby_started_at) * 1000, 1,
                )
            fold_provider_usage()
            duration_s = time.monotonic() - started
            duration_sec = max(0, int(round(duration_s)))
            self._active_sessions.discard(session_id)
            self._idle_connections.discard(session_id)
            if authorized_device_id and (self._idle_device_ws.get(authorized_device_id) or (None,))[0] == session_id:
                self._idle_device_ws.pop(authorized_device_id, None)
            if session_instant_connect:
                await report_active_usage_segment(close_reason)
            elif close_reason == 'hello_timeout' and counters['provider_sessions'] == 0:
                pass
            elif self.cfg.control_url and control_authorized and authorized_device_id:
                self._deduct_cached_quota(authorized_device_id, duration_sec)
                await self._enqueue_and_send_usage({
                    'session_id': session_id,
                    'device_id': authorized_device_id,
                    'provider': self.cfg.provider,
                    'model': session_overrides.get('model') or self.cfg.model,
                    'duration_sec': duration_sec,
                    'input_tokens': session_input_tokens,
                    'output_tokens': session_output_tokens,
                    'barge_in_count': counters['barge_in_count'],
                    'underruns': counters['downlink_underruns'],
                    'close_reason': close_reason,
                })
            counters['fault_domain'] = _classify_fault_domain(
                close_reason, dsp_degraded=bool(counters.get('dsp_degraded', False)),
            )
            self._recent_metrics.append({
                'session_id': session_id,
                'reason': close_reason,
                'duration_s': round(duration_s, 3),
                **counters,
            })
            log.info(
                'session=%s device=%s provider=%s duration=%.2fs reason=%s tokens=%d/%d counters=%s',
                session_id,
                authorized_device_id or '-',
                self.cfg.provider,
                duration_s,
                close_reason,
                session_input_tokens,
                session_output_tokens,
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
            ping_interval=25,
            ping_timeout=25,
            compression=None,
            close_timeout=2,
        )


async def main():
    cfg = Config.env()
    logging.basicConfig(level=logging.INFO, format='%(asctime)s %(name)s %(message)s')
    logging.getLogger('websockets').setLevel(logging.WARNING)
    async with Gateway(cfg).serve():
        log.info(
            'Nemo gateway mode=%s %s:%d max_sessions=%d control=%s pacing=%s lead_ms=%d burst=%d preroll=%d idle_s=%d max_s=%d allowlist=%d',
            cfg.provider,
            cfg.host,
            cfg.port,
            cfg.max_concurrent_sessions,
            'on' if cfg.control_url else 'off',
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
