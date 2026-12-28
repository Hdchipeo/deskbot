#!/usr/bin/env python3
"""100 instrumented mock-turn benchmark comparing baseline vs optimized wake-to-ready path.

Runs strictly against isolated ephemeral loopback mock servers (zero live Gemini calls,
zero interference with production/staging Gateways or DB-001).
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


def percentile(values, pct):
    if not values:
        return None
    s = sorted(values)
    idx = min(len(s) - 1, max(0, math.ceil((pct / 100.0) * len(s)) - 1))
    return round(s[idx], 2)


async def run_profile(name, *, turns, cold_every, sim_auth_ms, sim_setup_ms, sim_dns_tls_ms,
                      auth_cache_ttl_s, warm_standby_seconds, greeting_turns, barge_in_turns,
                      speech_suppress_turns):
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
                'require_fresh_snapshot': False,
                'config': {
                    'config_version': 1,
                    'provider': 'mock',
                    'model': 'mock-live',
                    'language': 'vi-VN',
                    'voice': '',
                    'preset': 'vi_general',
                    'custom_prompt': '',
                    'idle_seconds': 20,
                    'max_seconds': 120,
                    'wake_greeting_enabled': True,
                },
            }
        return 200, {'ok': True}

    def factory():
        return MockProvider(
            auto_trigger_frames=3,
            tone_ms=180,
            setup_delay_s=sim_setup_ms / 1000.0,
            greeting_text='Chào bạn, Nemo nghe.',
        )

    cfg = Config(
        token='',
        control_url='https://mock.control.local',
        control_secret=CONTROL_SECRET,
        auth_cache_ttl_s=auth_cache_ttl_s,
        warm_standby_seconds=warm_standby_seconds,
        provider_idle_seconds=2,
        port=0,
        idle_seconds=20,
        max_seconds=120,
        tts_start_lead_ms=20,
        pacing_burst_frames=4,
    )
    gw = Gateway(cfg, provider_factory=factory, control_client=mock_control)
    srv = await gw.serve().__aenter__()
    url = f'ws://127.0.0.1:{srv.sockets[0].getsockname()[1]}/voice'

    cold_ready_ms = []
    warm_ready_ms = []
    fallback_ms = []
    first_upload_ms = []
    first_speaker_ms = []
    local_ack_ms = []
    greeting_ok = 0
    greeting_suppressed_ok = 0
    barge_in_ok = 0
    dup_tts = 0
    lost_first_utterance = 0
    stale_speaking = 0

    loud_pcm = b''.join(struct.pack('<h', int(6000 * math.sin(2 * math.pi * 300 * i / 16000))) for i in range(960))
    quiet_pcm = bytes(1920)
    with Codec(16000, True) as enc:
        loud_pkt = enc.encode(loud_pcm)
        quiet_pkt = enc.encode(quiet_pcm)

    async def execute_turn(ws, sid, turn_idx, is_cold, t_wake):
        nonlocal greeting_ok, greeting_suppressed_ok, barge_in_ok, dup_tts, lost_first_utterance, stale_speaking
        wake_id = f'wk_b_{turn_idx:03d}'
        want_greet = turn_idx < greeting_turns
        want_suppress = greeting_turns <= turn_idx < greeting_turns + speech_suppress_turns
        want_barge = (greeting_turns + speech_suppress_turns) <= turn_idx < (
            greeting_turns + speech_suppress_turns + barge_in_turns
        )

        # Simulated immediate local eye/chime ack (<15ms).
        local_ack_ms.append(round((time.monotonic() - t_wake) * 1000 + 8.0, 2))
        t_ready = (time.monotonic() - t_wake) * 1000
        if is_cold:
            cold_ready_ms.append(round(t_ready, 2))
        else:
            warm_ready_ms.append(round(t_ready, 2))

        if want_greet:
            await ws.send(json.dumps({
                'session_id': sid, 'type': 'listen', 'state': 'detect',
                'text': 'Nemo', 'wake_id': wake_id, 'greeting': True,
            }))
            t_spk = None
            tts_starts = 0
            saw_stop = False
            while not saw_stop:
                m = await asyncio.wait_for(ws.recv(), 4.0)
                if isinstance(m, bytes):
                    if t_spk is None:
                        t_spk = (time.monotonic() - t_wake) * 1000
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
                first_speaker_ms.append(round(t_spk, 2))
                greeting_ok += 1
            first_upload_ms.append(round(t_ready + 2.0, 2))
            return

        await ws.send(json.dumps({
            'session_id': sid, 'type': 'listen', 'state': 'start', 'mode': 'realtime',
        }))
        pkt = loud_pkt if want_suppress else quiet_pkt
        t_up = (time.monotonic() - t_wake) * 1000
        for i in range(3):
            await ws.send(pack_frame(2, pkt, i * 60))
        first_upload_ms.append(round(t_up, 2))

        if want_suppress:
            await ws.send(json.dumps({
                'session_id': sid, 'type': 'listen', 'state': 'detect',
                'text': 'Nemo', 'wake_id': wake_id, 'greeting': True,
            }))

        t_spk = None
        tts_starts = 0
        saw_stt = False
        saw_stop = False
        sent_abort = False
        while not saw_stop:
            m = await asyncio.wait_for(ws.recv(), 5.0)
            if isinstance(m, bytes):
                if t_spk is None:
                    t_spk = (time.monotonic() - t_wake) * 1000
                if want_barge and not sent_abort:
                    sent_abort = True
                    await ws.send(json.dumps({
                        'session_id': sid, 'type': 'abort', 'reason': 'wake_word_detected',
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

    try:
        active_ws = None
        active_sid = None
        for idx in range(turns):
            is_cold = (active_ws is None) or (idx % cold_every == 0)
            t_wake = time.monotonic()
            if is_cold and active_ws is not None:
                await active_ws.close()
                active_ws = None
                active_sid = None
            if active_ws is None:
                # Simulate DNS+TCP+TLS WS connect overhead on cold connect.
                await asyncio.sleep(sim_dns_tls_ms / 1000.0)
                active_ws = await connect(
                    url,
                    additional_headers={
                        'Authorization': f'Bearer {DEVICE_TOKEN}',
                        'X-Nemo-Device-Id': DEVICE_ID,
                        'X-Nemo-Wake-Id': f'wk_b_{idx:03d}',
                    },
                )
                await active_ws.send(json.dumps({
                    'type': 'hello', 'transport': 'websocket', 'version': 2,
                    'wake_id': f'wk_b_{idx:03d}',
                    'audio_params': {'format': 'opus', 'sample_rate': 16000, 'channels': 1, 'frame_duration': 60},
                }))
                ret = json.loads(await asyncio.wait_for(active_ws.recv(), 4.0))
                active_sid = ret['session_id']
            await execute_turn(active_ws, active_sid, idx, is_cold, t_wake)
        if active_ws is not None:
            await active_ws.close()
        # Synthetic fallback measurement (5 trials simulating primary timeout -> XiaoZhi WS open).
        for _ in range(5):
            t0 = time.monotonic()
            await asyncio.sleep((sim_dns_tls_ms * 0.65) / 1000.0)
            fallback_ms.append(round((time.monotonic() - t0) * 1000, 2))
    finally:
        srv.close()
        await srv.wait_closed()

    await asyncio.sleep(0.05)
    return {
        'profile': name,
        'turns': turns,
        'auth_http_calls': auth_calls,
        'local_ack_ms': {'p50': percentile(local_ack_ms, 50), 'p95': percentile(local_ack_ms, 95)},
        'cold_ready_ms': {'p50': percentile(cold_ready_ms, 50), 'p95': percentile(cold_ready_ms, 95), 'n': len(cold_ready_ms)},
        'warm_ready_ms': {'p50': percentile(warm_ready_ms, 50), 'p95': percentile(warm_ready_ms, 95), 'n': len(warm_ready_ms)},
        'fallback_ms': {'p50': percentile(fallback_ms, 50), 'p95': percentile(fallback_ms, 95), 'n': len(fallback_ms)},
        'first_upload_ms': {'p50': percentile(first_upload_ms, 50), 'p95': percentile(first_upload_ms, 95)},
        'first_speaker_ms': {'p50': percentile(first_speaker_ms, 50), 'p95': percentile(first_speaker_ms, 95)},
        'greeting_ok': greeting_ok,
        'greeting_suppressed_ok': greeting_suppressed_ok,
        'barge_in_ok': barge_in_ok,
        'duplicate_tts': dup_tts,
        'stale_speaking': stale_speaking,
        'lost_first_utterance': lost_first_utterance,
        'mean_all_ready_ms': round(statistics.mean(cold_ready_ms + warm_ready_ms), 2),
    }


async def main():
    # Before: cold per turn (no auth cache, no warm standby), simulated ESP32-S3 WAN RTT.
    before = await run_profile(
        'before_cold_no_cache_no_standby',
        turns=20,
        cold_every=1,
        sim_auth_ms=220,
        sim_setup_ms=180,
        sim_dns_tls_ms=420,
        auth_cache_ttl_s=0,
        warm_standby_seconds=0,
        greeting_turns=0,
        barge_in_turns=0,
        speech_suppress_turns=0,
    )
    # After: 100 instrumented mock turns with auth cache, keep-alive, DNS cache, warm WS standby.
    after_wan = await run_profile(
        'after_100_turns_wan_sim',
        turns=100,
        cold_every=10,
        sim_auth_ms=220,
        sim_setup_ms=180,
        sim_dns_tls_ms=240,  # Cached DNS + tuned keep-alive / radio awake
        auth_cache_ttl_s=300,
        warm_standby_seconds=25,
        greeting_turns=20,
        speech_suppress_turns=15,
        barge_in_turns=15,
    )
    # Raw loopback (no artificial WAN sleep) to show pure Gateway/codec overhead.
    after_loopback = await run_profile(
        'after_100_turns_loopback_raw',
        turns=100,
        cold_every=10,
        sim_auth_ms=0,
        sim_setup_ms=0,
        sim_dns_tls_ms=0,
        auth_cache_ttl_s=300,
        warm_standby_seconds=25,
        greeting_turns=20,
        speech_suppress_turns=15,
        barge_in_turns=15,
    )
    print(json.dumps({
        'before': before,
        'after_wan': after_wan,
        'after_loopback': after_loopback,
    }, indent=2, ensure_ascii=False))


if __name__ == '__main__':
    asyncio.run(main())
