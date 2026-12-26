"""Isolated, fixed-profile Voice Studio DSP for PCM16 mono at 24 kHz."""

import asyncio
import io
import logging
import struct
import wave

log = logging.getLogger('nemo')
PROFILE = 'zephyr-38-8-p2-f103-v1'
PILOT_PERSONA = 'nemo_youthful_v1'
MAX_PCM_BYTES = 2880
_FLUSH = 0xffffffff
_U32 = struct.Struct('<I')
_REPLY = struct.Struct('<II')


class DspError(RuntimeError):
    """Native DSP worker unavailable or out of contract."""


class DspTurnFailed(DspError):
    """Processed audio already escaped this stage, so discard the current turn."""


class VoiceDsp:
    """One native worker and one serial stream per session or preview."""

    def __init__(self, executable, parameters=()):
        self.executable = executable
        self.parameters = tuple(str(value) for value in parameters)
        self.failed = False
        self.limited_samples = 0
        self._proc = None
        self._lock = asyncio.Lock()
        self._generation = None
        self._prefix = bytearray()
        self._odd = b''
        self._emitted = False
        self._input_bytes = 0
        self._output_bytes = 0

    async def _start(self):
        if self._proc is None:
            try:
                async with asyncio.timeout(2):
                    self._proc = await asyncio.create_subprocess_exec(
                        self.executable, *self.parameters,
                        stdin=asyncio.subprocess.PIPE,
                        stdout=asyncio.subprocess.PIPE,
                        stderr=asyncio.subprocess.DEVNULL,
                    )
                    if await self._proc.stdout.readexactly(4) != b'NDS1':
                        raise DspError('DSP worker version mismatch')
            except asyncio.CancelledError:
                await self.close()
                raise
            except (OSError, TimeoutError, asyncio.IncompleteReadError, DspError) as exc:
                await self.close()
                raise DspError('DSP worker startup failed') from exc

    async def prepare(self):
        async with self._lock:
            if self.executable and not self.failed:
                try:
                    await self._start()
                except DspError:
                    self.failed = True
                    log.warning('voice DSP unavailable, using bypass')

    async def _exchange(self, command, payload=b''):
        try:
            await self._start()
            proc = self._proc
            async with asyncio.timeout(0.25):
                proc.stdin.write(_U32.pack(command) + payload)
                await proc.stdin.drain()
                length, limited = _REPLY.unpack(await proc.stdout.readexactly(_REPLY.size))
                max_length = MAX_PCM_BYTES if command == _FLUSH else len(payload)
                if length > max_length or length % 2 or limited > length // 2:
                    raise DspError('invalid DSP worker output')
                output = await proc.stdout.readexactly(length)
            self.limited_samples += limited
            return output
        except asyncio.CancelledError:
            # A partial pipe reply must never be read by the next generation.
            await self.close()
            raise
        except (OSError, TimeoutError, asyncio.IncompleteReadError, DspError) as exc:
            await self.close()
            raise DspError('DSP worker transaction failed') from exc

    async def close(self):
        proc, self._proc = self._proc, None
        if proc is not None:
            if proc.returncode is None:
                try:
                    proc.kill()
                except ProcessLookupError:
                    pass
            await proc.wait()

    def _clear(self, generation):
        self._generation = generation
        self._prefix.clear()
        self._odd = b''
        self._emitted = False
        self._input_bytes = 0
        self._output_bytes = 0

    def _fallback(self):
        self.failed = True
        log.warning('voice DSP failed during a turn, later turns use bypass')
        emitted = self._emitted
        raw = bytes(self._prefix)
        self._clear(None)
        if emitted:
            raise DspTurnFailed('processed turn cancelled after DSP failure')
        return raw

    async def process(self, pcm, generation):
        if not pcm or not self.executable or self.failed:
            return pcm
        async with self._lock:
            if self.failed:
                return pcm
            try:
                if self._generation != generation:
                    previous = self._generation
                    self._clear(generation)
                    self._prefix.extend(pcm)
                    if previous is not None and self._proc is not None:
                        await self._exchange(0)
                elif not self._emitted:
                    self._prefix.extend(pcm)
                self._input_bytes += len(pcm)
                ready = self._odd + pcm
                end = len(ready) & ~1
                self._odd = ready[end:]
                output = bytearray()
                for pos in range(0, end, MAX_PCM_BYTES):
                    chunk = ready[pos:min(pos + MAX_PCM_BYTES, end)]
                    output.extend(await self._exchange(len(chunk), chunk))
                if output:
                    self._output_bytes += len(output)
                    self._emitted = True
                    self._prefix.clear()
                    return bytes(output)
                return b''
            except DspError:
                return self._fallback()

    async def flush(self, generation):
        if not self.executable or self.failed or self._generation != generation:
            return b''
        async with self._lock:
            if self._odd:
                raise ValueError('odd final PCM sample')
            try:
                output = await self._exchange(_FLUSH)
                if self._output_bytes + len(output) != self._input_bytes:
                    await self.close()
                    raise DspError('DSP worker changed turn sample count')
            except DspError:
                return self._fallback()
            self._clear(None)
            return output


async def process_preview_wav(wav, executable, chunk_bytes=960, *, parameters=(), strict=False):
    """Run preview PCM through the same worker and tail handling as realtime."""
    if not executable:
        return wav
    try:
        with wave.open(io.BytesIO(wav)) as source:
            if (source.getnchannels(), source.getsampwidth(), source.getframerate()) != (1, 2, 24000):
                raise ValueError('preview DSP requires 24 kHz mono PCM16')
            raw = source.readframes(source.getnframes())
    except (wave.Error, EOFError) as exc:
        raise ValueError('invalid preview WAV') from exc
    if chunk_bytes <= 0 or chunk_bytes % 2:
        raise ValueError('invalid preview chunk size')

    dsp = VoiceDsp(executable, parameters)
    try:
        chunks = [
            await dsp.process(raw[i:i + chunk_bytes], 0)
            for i in range(0, len(raw), chunk_bytes)
        ]
        chunks.append(await dsp.flush(0))
        if dsp.failed:
            if strict:
                raise DspError('DSP preview worker failed')
            return wav
    except DspTurnFailed:
        if strict:
            raise
        return wav
    finally:
        await dsp.close()
    pcm = b''.join(chunks)
    if len(pcm) != len(raw):
        raise ValueError('preview DSP length mismatch')
    output = io.BytesIO()
    with wave.open(output, 'wb') as target:
        target.setparams((1, 2, 24000, 0, 'NONE', 'not compressed'))
        target.writeframes(pcm)
    return output.getvalue()
