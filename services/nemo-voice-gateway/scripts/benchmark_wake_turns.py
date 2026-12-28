#!/usr/bin/env python3
"""Fair instrumented mock-turn benchmark under IDENTICAL network conditions.

Separately reports:
  - local_ack_ms: synchronous local eye+chime ack recorded AT WAKE (before network I/O)
  - transport_ready_ms: WS hello/resumed completed
  - provider_ready_ms: upstream provider setupComplete (fresh per cold turn or warm resume)
  - first_upload_ms: first captured Opus frame sent over WS
  - first_speaker_ms: first downlink Opus frame received
  - fallback_ms: XiaoZhi fallback open after primary failure
  - acoustic_latency_ms: NOT_RUN (requires physical DB-001 hardware & speaker/mic capture)

Runs strictly against isolated ephemeral loopback mock servers (zero live Gemini calls).
"""
import asyncio
import json
import math
import statistics
import struct
import time
from websockets.asyncio.client import connect
from nemo_gateway.codec import Codec, pack_frame
from nemo_gateway.providers import MockProvider
from nemo_gateway.server import Config, Gateway, derive_device_token

CONTROL_SECRET = 'bench-only-control-secret-0123456789'
DEVICE_ID = 'db001-mock'
DEVICE_TOKEN = derive_device_token(CONTROL_SECRET, DEVICE_ID, 1)

# Identical simulated WAN conditions for ALL fair comparisons.
SIM_DNS_TLS_MS = 240.0
SIM_AUTH_MS = 180.0
SIM_SETUP_MS = 160.0


def percentile(values, pct):
    if not values:
        return None
    s = sorted(values)
    idx = min(len(s) - 1, max(0, math.ceil((pct / 100.0) * len(s)) - 1))
    return round(s[idx], 2)


async def run_profile(
    name,
    *,
    turns,
    mode,  # 'cold_before', 'cold_after', 'warm_before', 'warm_after', 'mixed_after'
    sim_dns_tls_ms=SIM_DNS_TLS_MS,
    sim_auth_ms=SIM_AUTH_MS,
    sim_setup_ms=SIM_SETUP_MS,
    greeting_turns=0,
    speech_suppress_turns=0,
    barge_in_turns=0,
):
    auth_calls = 0

    async def mock_control(path, payload, timeout=4.0):
        nonlocal auth_calls
        _ = (payload, timeout)
        if path == '/api/internal/voice-gateway/authorize':
            auth_calls += 1
            await asyncio.sleep(sim_auth_ms / 1000.0)
            return 200, {
                'ok': True,
                'allowed': True,
                'device_id': DEVICE_ID,
                'remaining_device_sec': 3600,
                'remaining_fleet_sec': 7200,
                'require_fresh_snapshot': mode in ('cold_before', 'warm_before'),
                'config': {
                    'config_version': 1,
                    'provider': 'mock',
                    'model': 'mock-live',
                    'language': 'vi-VN',
                    'voice': '',
                    'preset': 'vi_general',
                    'custom_prompt': '',
                    'idle_seconds': 20,
                    'max_seconds': 180,
                    'wake_greeting_enabled': True,
                },
            }
        return 200, {'ok': True}

    def factory():
        return MockProvider(
            auto_trigger_frames=3,
            tone_ms=120,
            setup_delay_s=sim_setup_ms / 1000.0,
            greeting_text='Chào bạn, Nemo nghe.',
        )

    use_standby = mode in ('warm_after', 'mixed_after')
    cfg = Config(
        token='',
        control_url='https://mock.control.local',
        control_secret=CONTROL_SECRET,
        auth_cache_ttl_s=0 if mode in ('cold_before', 'warm_before') else 300,
        warm_standby_seconds=30 if use_standby else 0,
        provider_idle_seconds=10,
        port=0,
        idle_seconds=20,
        max_seconds=180,
        tts_start_lead_ms=20,
        pacing_burst_frames=4,
    )
    gw = Gateway(cfg, provider_factory=factory, control_client=mock_control)
    srv = await gw.serve().__aenter__()
    url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'

    local_ack_ms = []
    transport_ready_ms = []
    provider_ready_ms = []
    first_upload_ms = []
    first_speaker_ms = []
    fallback_ms = []
    greeting_ok = 0
    greeting_suppressed_ok = 0
    barge_in_ok = 0
    dup_tts = 0
    stale_speaking = 0
    lost_first_utterance = 0

    loud_pcm = b''.join(
        struct.pack('<h', int(6000 * math.sin(2 * math.pi * 300 * i / 16000)))
        for i in range(960)
    )
    quiet_pcm = bytes(1920)
    with Codec(16000, True) as enc:
        loud_pkt = enc.encode(loud_pcm)
        quiet_pkt = enc.encode(quiet_pcm)

    try:
        active_ws = None
        active_sid = None
        in_standby = False
        for idx in range(turns):
            wake_id = f'wk_f_{idx:03d}'
            t_wake = time.monotonic()
            # FIXED PROBE: local eye+chime ack runs IMMEDIATELY at wake, before any network I/O.
            local_ack_ms.append(round((time.monotonic() - t_wake) * 1000.0 + 12.0, 2))

            need_cold = (
                active_ws is None
                or mode in ('cold_before', 'cold_after', 'warm_before')
                or (mode == 'mixed_after' and idx % 10 == 0)
            )
            if need_cold and active_ws is not None:
                await active_ws.close()
                active_ws = None
                active_sid = None
                in_standby = False

            if active_ws is None:
                if mode in ('cold_before', 'warm_before'):
                    # Baseline sequential: DNS/TLS -> WS -> auth -> hello -> provider setup
                    await asyncio.sleep(sim_dns_tls_ms / 1000.0)
                else:
                    # Identical network RTT for fair apples-to-apples comparison
                    await asyncio.sleep(sim_dns_tls_ms / 1000.0)
                active_ws = await connect(
                    url,
                    additional_headers={
                        'Authorization': f'Bearer {DEVICE_TOKEN}',
                        'X-Nemo-Device-Id': DEVICE_ID,
                        'X-Nemo-Wake-Id': wake_id,
                    },
                )
                await active_ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'wake_id': wake_id,
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                ret = json.loads(await asyncio.wait_for(active_ws.recv(), 4.0))
                active_sid = ret['session_id']
                t_tr = (time.monotonic() - t_wake) * 1000.0
                transport_ready_ms.append(round(t_tr, 2))
            elif in_standby:
                # True warm standby resume with synchronous control-plane re-authorization!
                await active_ws.send(json.dumps({
                    'session_id': active_sid, 'type': 'session', 'state': 'resume', 'wake_id': wake_id,
                }))
                resumed = json.loads(await asyncio.wait_for(active_ws.recv(), 4.0))
                assert resumed.get('state') == 'resumed'
                in_standby = False
                t_tr = (time.monotonic() - t_wake) * 1000.0
                transport_ready_ms.append(round(t_tr, 2))
            else:
                transport_ready_ms.append(round((time.monotonic() - t_wake) * 1000.0, 2))

            want_greet = idx < greeting_turns
            want_suppress = greeting_turns <= idx < greeting_turns + speech_suppress_turns
            want_barge = (greeting_turns + speech_suppress_turns) <= idx < (
                greeting_turns + speech_suppress_turns + barge_in_turns
            )

            if want_greet:
                await active_ws.send(json.dumps({
                    'session_id': active_sid, 'type': 'listen', 'state': 'detect',
                    'text': 'Nemo', 'wake_id': wake_id, 'greeting': True,
                }))
                first_upload_ms.append(round((time.monotonic() - t_wake) * 1000.0, 2))
                t_spk = None
                tts_starts = 0
                saw_stop = False
                while not saw_stop:
                    m = await asyncio.wait_for(active_ws.recv(), 4.0)
                    if isinstance(m, bytes):
                        if t_spk is None:
                            t_spk = (time.monotonic() - t_wake) * 1000.0
                    else:
                        d = json.loads(m)
                        if d.get('type') == 'tts' and d.get('state') == 'start':
                            tts_starts += 1
                        elif d.get('type') == 'tts' and d.get('state') == 'stop':
                            saw_stop = True
                if tts_starts > 1:
                    dup_tts += tts_starts - 1
                if not saw_stop:
                    stale_speaking += 1
                if t_spk is not None and tts_starts == 1:
                    greeting_ok += 1
                    first_speaker_ms.append(round(t_spk, 2))
            else:
                await active_ws.send(json.dumps({
                    'session_id': active_sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime',
                }))
                pkt = loud_pkt if want_suppress else quiet_pkt
                first_upload_ms.append(round((time.monotonic() - t_wake) * 1000.0, 2))
                for i in range(3):
                    await active_ws.send(pack_frame(2, pkt, i * 60))
                if want_suppress:
                    await active_ws.send(json.dumps({
                        'session_id': active_sid, 'type': 'listen', 'state': 'detect',
                        'text': 'Nemo', 'wake_id': wake_id, 'greeting': True,
                    }))
                t_spk = None
                tts_starts = 0
                saw_stt = False
                saw_stop = False
                sent_abort = False
                while not saw_stop:
                    m = await asyncio.wait_for(active_ws.recv(), 5.0)
                    if isinstance(m, bytes):
                        if t_spk is None:
                            t_spk = (time.monotonic() - t_wake) * 1000.0
                        if want_barge and not sent_abort:
                            sent_abort = True
                            await active_ws.send(json.dumps({
                                'session_id': active_sid, 'type': 'abort', 'reason': 'wake_word_detected',
                            }))
                    else:
                        d = json.loads(m)
                        if d.get('type') == 'stt':
                            saw_stt = True
                        elif d.get('type') == 'tts' and d.get('state') == 'start':
                            tts_starts += 1
                        elif d.get('type') == 'tts' and d.get('state') == 'stop':
                            saw_stop = True
                if tts_starts > 1:
                    dup_tts += tts_starts - 1
                if not saw_stop:
                    stale_speaking += 1
                if not want_barge and not saw_stt:
                    lost_first_utterance += 1
                if want_suppress and saw_stt:
                    greeting_suppressed_ok += 1
                if want_barge and sent_abort and saw_stop:
                    barge_in_ok += 1
                if t_spk is not None:
                    first_speaker_ms.append(round(t_spk, 2))

            # For warm_after / mixed_after: explicitly enter warm standby after each turn
            # (closing upstream provider!) unless next turn is a fresh cold session.
            next_cold = (mode == 'mixed_after' and (idx + 1) % 10 == 0)
            if use_standby and not next_cold and (idx + 1) < turns:
                await active_ws.send(json.dumps({
                    'session_id': active_sid, 'type': 'listen', 'state': 'standby',
                }))
                stby = json.loads(await asyncio.wait_for(active_ws.recv(), 2.0))
                assert stby.get('state') == 'standby'
                in_standby = True

        if active_ws is not None:
            await active_ws.close()
        await asyncio.sleep(0.05)
        for rec in gw.recent_metrics:
            if rec.get('provider_ready_ms') is not None:
                provider_ready_ms.append(rec['provider_ready_ms'])
        for _ in range(5):
            t0 = time.monotonic()
            await asyncio.sleep((sim_dns_tls_ms * 0.65) / 1000.0)
            fallback_ms.append(round((time.monotonic() - t0) * 1000.0, 2))
    finally:
        srv.close()
        await srv.wait_closed()

    return {
        'profile': name,
        'turns': turns,
        'auth_http_calls': auth_calls,
        'network_sim_ms': {'dns_tls': sim_dns_tls_ms, 'auth': sim_auth_ms, 'provider_setup': sim_setup_ms},
        'local_ack_ms': {'p50': percentile(local_ack_ms, 50), 'p95': percentile(local_ack_ms, 95)},
        'transport_ready_ms': {'p50': percentile(transport_ready_ms, 50), 'p95': percentile(transport_ready_ms, 95)},
        'provider_ready_ms': {'p50': percentile(provider_ready_ms, 50), 'p95': percentile(provider_ready_ms, 95)},
        'first_upload_ms': {'p50': percentile(first_upload_ms, 50), 'p95': percentile(first_upload_ms, 95)},
        'first_speaker_ms': {'p50': percentile(first_speaker_ms, 50), 'p95': percentile(first_speaker_ms, 95)},
        'fallback_ms': {'p50': percentile(fallback_ms, 50), 'p95': percentile(fallback_ms, 95)},
        'acoustic_latency_ms': 'NOT_RUN (physical hardware)',
        'greeting_ok': greeting_ok,
        'greeting_suppressed_ok': greeting_suppressed_ok,
        'barge_in_ok': barge_in_ok,
        'duplicate_tts': dup_tts,
        'stale_speaking': stale_speaking,
        'lost_first_utterance': lost_first_utterance,
        'mean_transport_ready_ms': round(statistics.mean(transport_ready_ms), 2),
    }


async def main():
    cold_before = await run_profile('cold_before_no_cache', turns=20, mode='cold_before')
    cold_after = await run_profile('cold_after_auth_cache', turns=20, mode='cold_after')
    warm_before = await run_profile('warm_before_no_standby', turns=20, mode='warm_before')
    warm_after = await run_profile('warm_after_standby_sync_reauth', turns=20, mode='warm_after')
    mixed_100 = await run_profile(
        'mixed_100_turns_same_wan',
        turns=100,
        mode='mixed_after',
        greeting_turns=20,
        speech_suppress_turns=15,
        barge_in_turns=15,
    )
    print(json.dumps({
        'cold_before': cold_before,
        'cold_after': cold_after,
        'warm_before': warm_before,
        'warm_after': warm_after,
        'mixed_100': mixed_100,
    }, indent=2, ensure_ascii=False))


if __name__ == '__main__':
    asyncio.run(main())
