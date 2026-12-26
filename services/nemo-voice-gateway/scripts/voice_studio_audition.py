"""Generate paired Vietnamese Gemini Live samples for the Voice Studio pilot."""

import argparse
import asyncio
import os
import re
from pathlib import Path

from nemo_gateway.providers import ProviderError, synthesize_voice_preview

VARIANTS = ('nemo_youthful_vi_v1', 'nemo_youthful_v1')


async def generate(key, jobs):
    for voice, persona, path in jobs:
        try:
            wav = await synthesize_voice_preview(key, 'gemini-live-1', voice, 'vi-VN', persona)
        except ProviderError as exc:
            raise SystemExit(f'{voice} / {persona}: {exc.code}') from None
        with path.open('xb') as output:
            output.write(wav)
        print(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', required=True, type=Path)
    parser.add_argument('--live', action='store_true', help='Open one Gemini Live session per missing sample')
    parser.add_argument('voices', nargs='+', help='Up to four voices from the Voice Studio trial catalog')
    args = parser.parse_args()
    if not 1 <= len(set(args.voices)) == len(args.voices) <= 4 or any(
        not re.fullmatch(r'[A-Za-z0-9_-]{1,32}', voice) for voice in args.voices
    ):
        parser.error('Supply one to four distinct voice IDs')

    jobs = [
        (voice, persona, args.output_dir / f'{voice}_{persona}_vi-VN.wav')
        for voice in args.voices
        for persona in VARIANTS
    ]
    jobs = [job for job in jobs if not job[2].exists()]
    if not args.live:
        for voice, persona, path in jobs:
            print(f'{voice} / {persona} -> {path}')
        print(f'{len(jobs)} planned Gemini sessions')
        return

    key = os.environ.get('GEMINI_API_KEY')
    if not key or os.environ.get('NEMO_LIVE_CONFIRM') != 'YES':
        parser.error('Live mode requires GEMINI_API_KEY and NEMO_LIVE_CONFIRM=YES')
    args.output_dir.mkdir(parents=True, exist_ok=True)
    asyncio.run(generate(key, jobs))


if __name__ == '__main__':
    main()
