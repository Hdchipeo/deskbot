"""Generate a bounded bank of real Gemini Live greetings and validate the WAV pairs."""

import argparse
import asyncio
from datetime import datetime, timezone
import io
import json
import os
from pathlib import Path
import re
import struct
import unicodedata
import wave

from nemo_gateway.providers import ProviderError, synthesize_voice_preview, wrap_pcm16_wav
from nemo_gateway.voice_dsp import PILOT_PERSONA, PROFILE, process_preview_wav
from scripts.capture_studio_preview import MODEL, LANGUAGE, digest, pcm_evidence

IDENTITY = (
    'You ARE Nemo, a friendly desk companion. Never address the user as Nemo. '
    'Speak naturally in Southern Vietnamese, with expressive but concise delivery. '
    'Output only the requested line.'
)
PLAN = {
    'zephyr-b': ('Zephyr', PROFILE, {
        'playful': ('Hí! Nemo đây nè!', 'playful, with a small smile'),
        'friendly': ('Ơi, Nemo nghe nè!', 'warm and attentive'),
        'energetic': ('Nemo đây! Chiến thôi!', 'upbeat but conversational'),
    }),
    'sadachbia-06': ('Sadachbia', 'bypass', {
        'friendly': ('Ơi, Nemo nghe nè!', 'warm and attentive'),
        'humorous': ('Có mặt! Kêu Nemo chi đó?', 'dry, light humor'),
        'calm': ('Mình đây, bạn nói đi.', 'calm and welcoming'),
    }),
}


def words(text):
    return re.findall(r'[^\W_]+', unicodedata.normalize('NFC', text).casefold())


def trim_edges(wav):
    with wave.open(io.BytesIO(wav)) as stream:
        pcm = stream.readframes(stream.getnframes())
    samples = list(struct.iter_unpack('<h', pcm))
    block = 240
    active = [index for index in range(0, len(samples), block)
              if max(abs(x[0]) for x in samples[index:index + block]) >= 160]
    if not active:
        raise ValueError('no audible frames')
    start = max(0, active[0] - 4 * block)
    end = min(len(samples), active[-1] + 6 * block)
    return wrap_pcm16_wav(pcm[start * 2:end * 2], sample_rate=24000, channels=1), [start, end]


async def capture(output, worker, key):
    output.mkdir(parents=True, exist_ok=False)
    attempts = output / 'attempts'
    attempts.mkdir()
    ledger = output / 'attempts.jsonl'

    async def take(item, retry=None):
        preset, voice, profile, style, line, direction = item
        number = len(ledger.read_text().splitlines()) + 1 if ledger.exists() else 1
        assert number <= 10
        prompt = (f'{IDENTITY} Preserve the preset personality. Delivery: {direction}. '
                  f'Say precisely this line at an unhurried pace: “{line}”')
        if retry == 'transcript':
            prompt += ' Do not converse with the user or add any words. The quoted line is your entire reply.'
        if retry == 'duration':
            prompt += ' Keep the spoken line within two seconds, with a single natural breath and no long pause.'
        receipt = dict(attempt=number, preset_id=preset, voice=voice, profile=profile,
                       style=style, text=line, model=MODEL, language=LANGUAGE,
                       persona=PILOT_PERSONA, provider='gemini_live', system_instruction=prompt,
                       captured_at=datetime.now(timezone.utc).isoformat(), retry_reason=retry)
        transcript = []
        try:
            source = await synthesize_voice_preview(
                key, MODEL, voice, LANGUAGE, PILOT_PERSONA,
                'Perform the exact one-line Nemo greeting specified in your system instruction.',
                transcript, system_instruction=prompt,
            )
            receipt['transcript'] = ''.join(transcript).strip()
            receipt['source_capture_sha256'] = digest(source)
            (attempts / f'{number:02d}-{preset}-{style}.wav').write_bytes(source)
            pcm_evidence(source)
            raw, bounds = trim_edges(source)
            a = pcm_evidence(raw)
            duration = a['frames'] / 24000
            receipt.update(duration_seconds=duration, trim_frames=bounds)
            if words(receipt['transcript']) != words(line):
                receipt['result'] = 'transcript'
            elif not 1 <= duration <= 2:
                receipt['result'] = 'duration'
            else:
                processed = raw if profile == 'bypass' else await process_preview_wav(
                    raw, str(worker), strict=True,
                )
                b = pcm_evidence(processed)
                if a['frames'] != b['frames'] or (profile != 'bypass' and raw == processed):
                    raise ValueError('DSP parity failure')
                stem = output / f'{preset}-{style}'
                stem.with_suffix('.raw.wav').write_bytes(raw)
                stem.with_suffix('.processed.wav').write_bytes(processed)
                receipt.update(result='pass', raw=a, processed=b, source_sha256=digest(raw),
                               dsp_worker_sha256=digest(worker.read_bytes()) if profile != 'bypass' else None)
                stem.with_suffix('.json').write_text(json.dumps(receipt, ensure_ascii=False, indent=2) + '\n')
        except ProviderError as error:
            receipt.update(result='provider', error=error.code)
        except ValueError as error:
            receipt.update(result='pcm', error=str(error))
        with ledger.open('a', encoding='utf-8') as log:
            log.write(json.dumps(receipt, ensure_ascii=False) + '\n')
        print(f"{number}/10 {preset} {style}: {receipt['result']} {receipt.get('duration_seconds', '')}", flush=True)
        return receipt['result']

    queue = []
    for preset, (voice, profile, styles) in PLAN.items():
        for style, (line, direction) in styles.items():
            item = (preset, voice, profile, style, line, direction)
            result = await take(item)
            if result != 'pass':
                queue.append((item, result))
    # Prefer the shared comparison line, then cover missing styles before repeating a retry.
    queue.sort(key=lambda entry: entry[0][3] != 'friendly')
    for retry_number in range(4):
        if not queue:
            break
        item, reason = queue.pop(0)
        result = await take(item, reason)
        if result != 'pass':
            queue.append((item, result))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output', type=Path, help='New output directory')
    parser.add_argument('worker', type=Path)
    args = parser.parse_args()
    key = os.environ.get('GEMINI_API_KEY')
    if not key or os.environ.get('NEMO_LIVE_CONFIRM') != 'YES' or not args.worker.is_file():
        parser.error('Live approval, API key and native DSP worker are required')
    asyncio.run(capture(args.output, args.worker, key))
