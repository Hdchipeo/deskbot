"""Offline benchmark of the actual Gateway worker, including pipe and event-loop time."""

import argparse
import asyncio
import csv
import math
import random
import struct
import time
import wave
from collections import defaultdict
from pathlib import Path

from nemo_gateway.voice_dsp import VoiceDsp

RATE = 24000
FRAME_MS = (20, 40, 60)


def p95(values):
    return sorted(values)[math.ceil(0.95 * len(values)) - 1]


def read_pcm(path):
    with wave.open(str(path)) as wav:
        if (wav.getframerate(), wav.getnchannels(), wav.getsampwidth()) != (RATE, 1, 2):
            raise ValueError('Use PCM16 mono at 24 kHz')
        return wav.readframes(wav.getnframes())


async def run_session(worker, raw, runs, slot):
    rng = random.Random(20261226 + slot)
    dsp = VoiceDsp(worker)
    try:
        await dsp.prepare()
        if dsp.failed:
            raise RuntimeError('Could not start DSP worker')
        rows = []
        for iteration in range(runs):
            # Exercise all fixed sizes and a reproducible irregular 10–60 ms source.
            chunk_ms = (20, 40, 60, None)[(iteration + slot) % 4]
            starts = {}
            output = bytearray()
            position = 0
            ready_at = 0.0
            service_ms = 0.0
            bypass_starts = {}
            limited_before = dsp.limited_samples
            while position < len(raw):
                chunk = raw[position:position + 48 * (chunk_ms or rng.randint(10, 60))]
                position += len(chunk)
                arrived = position / 48
                t0 = time.perf_counter_ns()
                output.extend(await dsp.process(chunk, iteration))
                spent = (time.perf_counter_ns() - t0) / 1e6
                service_ms += spent
                ready_at = max(arrived, ready_at) + spent
                for frame in FRAME_MS:
                    if position >= frame * 48:
                        bypass_starts.setdefault(frame, arrived)
                    if len(output) >= frame * 48:
                        starts.setdefault(frame, ready_at)
            t0 = time.perf_counter_ns()
            output.extend(await dsp.flush(iteration))
            service_ms += (time.perf_counter_ns() - t0) / 1e6
            if dsp.failed or len(output) != len(raw):
                raise RuntimeError('DSP degraded or changed sample count')
            peak = max(abs(value) for value, in struct.iter_unpack('<h', output))
            for frame in FRAME_MS:
                rows.append({
                    'input_ms': chunk_ms or 'varying',
                    'output_ms': frame,
                    'added_ms': starts[frame] - bypass_starts[frame],
                    'rtf': service_ms / (len(raw) / 48),
                    'peak_pcm': peak,
                    'limited_samples': dsp.limited_samples - limited_before,
                })
        return rows
    finally:
        await dsp.close()


async def benchmark(worker, raw, output, repeats):
    rows = []
    for count in (1, 5, 10):
        batch = await asyncio.gather(*(run_session(worker, raw, repeats, slot) for slot in range(count)))
        cases = defaultdict(list)
        for result in batch:
            for row in result:
                rows.append({'sessions': count, **row})
                cases[row['input_ms'], row['output_ms']].append(row['added_ms'])
        measured = [row for result in batch for row in result]
        worst_p95 = max(p95(delta) for delta in cases.values())
        rtf = p95([row['rtf'] for row in measured])
        peak = max(row['peak_pcm'] for row in measured)
        print(f'sessions={count} turns={count * repeats} '
              f'worst_case_p95_ms={worst_p95:.3f} rtf_p95={rtf:.5f} peak_pcm={peak}', flush=True)
    with output.open('w', newline='') as file:
        writer = csv.DictWriter(file, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker', required=True)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--csv', type=Path, required=True)
    parser.add_argument('--repeats', type=int, default=24)
    args = parser.parse_args()
    if args.repeats < 4:
        parser.error('--repeats must be at least 4')
    asyncio.run(benchmark(args.worker, read_pcm(args.source), args.csv, args.repeats))


if __name__ == '__main__':
    main()
