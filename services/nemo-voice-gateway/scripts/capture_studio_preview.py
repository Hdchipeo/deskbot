"""Capture the two approved Studio samples, or finish DSP from saved raw WAVs."""

import argparse
import asyncio
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import wave

from nemo_gateway.providers import ProviderError, synthesize_voice_preview
from nemo_gateway.voice_dsp import PILOT_PERSONA, PROFILE, process_preview_wav

MODEL = 'gemini-live-1'
LANGUAGE = 'vi-VN'
TEXT = 'Chào bạn, mình là Nemo. Hôm nay mình cùng trò chuyện nhé!'
PRESETS = {'zephyr-b': ('Zephyr', PROFILE), 'sadachbia-06': ('Sadachbia', 'bypass')}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def pcm_evidence(wav):
    with wave.open(io.BytesIO(wav)) as audio:
        fmt = audio.getnchannels(), audio.getsampwidth(), audio.getframerate()
        if fmt != (1, 2, 24000) or not 12000 <= audio.getnframes() <= 192000:
            raise ValueError('Expected a short nonempty 24 kHz PCM16 mono sample')
        samples = [x[0] for x in struct.iter_unpack('<h', audio.readframes(audio.getnframes()))]
    peak = max(map(abs, samples))
    if not 0 < peak < 32767:
        raise ValueError(f'Sample is silent or clips (peak {peak})')
    return {'sha256': digest(wav), 'frames': len(samples), 'peak_pcm16': peak, 'clipped_samples': 0}


async def capture(args):
    key = os.environ.get('GEMINI_API_KEY')
    if args.live and (not key or os.environ.get('NEMO_LIVE_CONFIRM') != 'YES'):
        raise SystemExit('Live capture requires GEMINI_API_KEY and NEMO_LIVE_CONFIRM=YES')
    failed = False
    for preset, (voice, profile) in PRESETS.items():
        folder = args.output / preset
        folder.mkdir(parents=True, exist_ok=True)
        raw_path = folder / 'raw.wav'
        receipt = folder / 'capture.json'
        if not raw_path.exists():
            if not args.live:
                print(f'{preset}: missing raw WAV')
                failed = True
                continue
            # A receipt is created only after a successful Gemini response.
            transcript = []
            try:
                raw = await synthesize_voice_preview(
                    key, MODEL, voice, LANGUAGE, PILOT_PERSONA, TEXT, transcript,
                )
            except ProviderError as error:
                print(f'{preset}: Gemini Live {error.code}; no retry')
                failed = True
                continue
            raw_path.write_bytes(raw)
            receipt.write_text(json.dumps({
                'provider': 'gemini_live', 'model': MODEL, 'voice': voice,
                'language': LANGUAGE, 'persona': PILOT_PERSONA, 'profile': profile,
                'text': TEXT, 'transcript': ''.join(transcript).strip(),
                'source_sha256': digest(raw),
            }, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        raw, source = raw_path.read_bytes(), json.loads(receipt.read_text(encoding='utf-8'))
        if source['source_sha256'] != digest(raw):
            raise ValueError(f'{preset}: raw WAV differs from capture receipt')
        raw_evidence = pcm_evidence(raw)
        processed = raw if profile == 'bypass' else await process_preview_wav(
            raw, str(args.worker), strict=True,
        )
        processed_evidence = pcm_evidence(processed)
        if processed_evidence['frames'] != raw_evidence['frames']:
            raise ValueError(f'{preset}: DSP changed the source duration')
        if profile != 'bypass' and raw == processed:
            raise ValueError(f'{preset}: DSP returned unprocessed audio')
        (folder / 'processed.wav').write_bytes(processed)
        manifest = {
            **source, 'preset_id': preset,
            'dsp_worker_sha256': digest(args.worker.read_bytes()) if profile != 'bypass' else None,
            'raw': raw_evidence, 'processed': processed_evidence,
        }
        (folder / 'manifest.json').write_text(
            json.dumps(manifest, ensure_ascii=False, indent=2) + '\n', encoding='utf-8',
        )
        print(f"{preset}: {len(raw) - 44} PCM bytes, {raw_evidence['frames'] / 24000:.3f}s, zero clipping in A/B")
    if failed:
        raise SystemExit(1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--worker', required=True, type=Path)
    parser.add_argument('--live', action='store_true', help='One Gemini session per missing raw WAV')
    args = parser.parse_args()
    if not args.worker.is_file():
        parser.error('Pass the native Gateway DSP worker')
    asyncio.run(capture(args))


if __name__ == '__main__':
    main()
