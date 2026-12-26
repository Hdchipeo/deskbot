"""Simulated Deskbot. No microphone capture, no audio file unless you pass --output."""
import argparse
import asyncio
import json
import os
import time
import wave
from websockets.asyncio.client import connect
from nemo_gateway.codec import Codec, pack_frame, unpack_frame


async def run_turn(ws, version, session_id, pcm, mode, abort_after_frames=0):
    await ws.send(json.dumps({
        'type': 'listen',
        'state': 'start',
        'mode': mode,
        'session_id': session_id,
    }))
    out = bytearray()
    events = []
    first_audio = None
    stop_sent = None
    aborted = False
    frames_seen = 0

    async def receive():
        nonlocal first_audio, aborted, frames_seen
        with Codec(24000, False) as decoder:
            async for msg in ws:
                if isinstance(msg, bytes):
                    if first_audio is None:
                        first_audio = time.monotonic()
                    frames_seen += 1
                    out.extend(decoder.decode(unpack_frame(version, msg)))
                    if abort_after_frames and not aborted and frames_seen >= abort_after_frames:
                        aborted = True
                        await ws.send(json.dumps({
                            'type': 'abort',
                            'reason': 'wake_word_detected',
                            'session_id': session_id,
                        }))
                else:
                    event = json.loads(msg)
                    events.append(event)
                    print(event.get('type'), event.get('state', ''), event.get('text', ''))
                    if event.get('type') == 'tts' and event.get('state') == 'stop':
                        return

    task = asyncio.create_task(receive())
    try:
        with Codec(16000, True) as encoder:
            for i in range(0, len(pcm), 1920):
                chunk = pcm[i:i + 1920].ljust(1920, b'\0')
                await ws.send(pack_frame(version, encoder.encode(chunk), i // 32))
                await asyncio.sleep(0.06)
        if mode == 'manual':
            stop_sent = time.monotonic()
            await ws.send(json.dumps({
                'type': 'listen',
                'state': 'stop',
                'session_id': session_id,
            }))
        await asyncio.wait_for(task, 40)
    finally:
        task.cancel()
        await asyncio.gather(task, return_exceptions=True)

    return out, events, first_audio, stop_sent, frames_seen


async def trial(args):
    if args.input:
        with wave.open(args.input, 'rb') as wav:
            if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) != (1, 2, 16000):
                raise SystemExit('Input must be WAV mono PCM16 16kHz')
            if wav.getnframes() > 16000 * 20:
                raise SystemExit('Pilot input must be <=20 seconds')
            pcm = wav.readframes(wav.getnframes())
    else:
        # In auto mode, send 1.2s (20 frames) so MockProvider auto-triggers at frame 15.
        duration_s = 1.2 if args.mode != 'manual' else 0.5
        pcm = bytes(int(16000 * duration_s) * 2)

    headers = {
        'Authorization': 'Bearer ' + os.environ['NEMO_TOKEN'],
        'Protocol-Version': str(args.version),
        'Device-Id': args.device_id,
        'X-Nemo-Device-Id': args.device_id,
        'Client-Id': 'nemo-pilot',
    }
    async with connect(args.url, additional_headers=headers, max_size=16384) as ws:
        t0 = time.monotonic()
        await ws.send(json.dumps({
            'type': 'hello',
            'transport': 'websocket',
            'version': args.version,
            'audio_params': {
                'format': 'opus',
                'sample_rate': 16000,
                'channels': 1,
                'frame_duration': 60,
            },
        }))
        hello = json.loads(await ws.recv())
        hello_ms = (time.monotonic() - t0) * 1000
        print(f'HELLO ({hello_ms:.1f} ms)', hello['audio_params'])
        session_id = hello['session_id']

        if args.test_barge_in:
            out1, ev1, _, _, f1 = await run_turn(
                ws, args.version, session_id, pcm, args.mode, abort_after_frames=1
            )
            if not any(e.get('type') == 'tts' and e.get('state') == 'stop' for e in ev1):
                raise SystemExit('Barge-in turn did not receive tts.stop')
            print(f'BARGE-IN turn1 aborted cleanly after {f1} frame(s), {len(out1)} PCM bytes')

        last_out = bytearray()
        for turn_idx in range(args.turns):
            out, _events, first_audio, stop_sent, frames_seen = await run_turn(
                ws, args.version, session_id, pcm, args.mode
            )
            if not out:
                raise SystemExit(f'No output audio received on turn {turn_idx + 1}')
            last_out = out
            print(
                f'PASS turn {turn_idx + 1}/{args.turns}: {len(out)} PCM bytes '
                f'({len(out) / 48000:.2f}s, {frames_seen} frames)'
            )
            if first_audio is not None and stop_sent is not None:
                delta_ms = (first_audio - stop_sent) * 1000
                print(
                    f'Explicit stop-to-first packet: {delta_ms:.1f} ms '
                    '(simulator only; may precede stop with server VAD)'
                )

        if args.output:
            with wave.open(args.output, 'wb') as wav:
                wav.setnchannels(1)
                wav.setsampwidth(2)
                wav.setframerate(24000)
                wav.writeframes(last_out)
            print('Saved requested output:', args.output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--url', default='ws://127.0.0.1:8080/voice')
    parser.add_argument('--version', type=int, choices=[1, 2, 3], default=1)
    parser.add_argument('--mode', choices=['manual', 'auto'], default='manual')
    parser.add_argument('--device-id', default='DB-001-sim')
    parser.add_argument('--turns', type=int, default=1)
    parser.add_argument('--test-barge-in', action='store_true')
    parser.add_argument('--input', help='WAV mono PCM16 16kHz; omit for mock silence')
    parser.add_argument('--output', help='Optional WAV output at 24kHz')
    asyncio.run(trial(parser.parse_args()))


if __name__ == '__main__':
    main()
