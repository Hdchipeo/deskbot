"""Provider boundary. Mock never makes external requests. Gemini is opt-in."""
import asyncio
import base64
import json
import math
import random
import struct
from websockets.asyncio.client import connect
from websockets.exceptions import ConnectionClosed, InvalidStatus


class ProviderError(RuntimeError):
    """Classified upstream provider error with a sanitized ASCII code."""

    def __init__(self, code: str):
        super().__init__(code)
        self.code = code


def _classify_gemini_close(code, reason: str) -> str:
    low = (reason or '').lower()
    if any(tok in low for tok in ('credit', 'prepayment', 'billing')):
        return 'provider_billing_depleted'
    if any(tok in low for tok in ('quota', 'rate limit', 'resource exhausted')):
        return 'provider_quota_exceeded'
    if code == 1008 or any(tok in low for tok in ('api key', 'unauthorized', 'permission')):
        return 'provider_auth_failed'
    return f'provider_closed_{code or 1006}'


def _classify_http_status(status_code: int) -> str:
    if status_code in (401, 403):
        return 'provider_auth_failed'
    if status_code == 402:
        return 'provider_billing_depleted'
    if status_code == 429:
        return 'provider_quota_exceeded'
    return f'provider_http_{status_code}'


class MockProvider:
    """Deterministic local tone provider supporting manual and DB-001 auto listen modes."""

    def __init__(
        self,
        tone_ms=180,
        auto_trigger_frames=15,
        text='MOCK: đường âm thanh hoạt động.',
        greeting_text='Chào bạn, Nemo đang nghe.',
        setup_delay_s=0.0,
        audio_delay_s=0.0,
        fail_audio_send=False,
        stall_after_chunks=0,
    ):
        self.tone_ms = int(tone_ms)
        self.auto_trigger_frames = int(auto_trigger_frames)
        self.text = text
        self.greeting_text = greeting_text
        self.setup_delay_s = float(setup_delay_s)
        self.audio_delay_s = float(audio_delay_s)
        self.fail_audio_send = bool(fail_audio_send)
        self.stall_after_chunks = int(stall_after_chunks)
        self.queue = asyncio.Queue(maxsize=32)
        self.received = 0
        self.frame_count = 0
        self.listen_mode = 'manual'
        self._auto_triggered = False
        self.greeting_count = 0
        self.closed = False

    async def start(self):
        if self.setup_delay_s > 0:
            await asyncio.sleep(self.setup_delay_s)

    def set_listen_mode(self, mode):
        if mode in ('manual', 'auto', 'realtime'):
            self.listen_mode = mode
        else:
            self.listen_mode = 'auto'
        self._auto_triggered = False
        self.frame_count = 0
        self.received = 0

    async def _emit_mock_turn(self, text=None, tone_ms=None, include_stt=True):
        eff_tone_ms = self.tone_ms if tone_ms is None else int(tone_ms)
        sample_count = 24000 * eff_tone_ms // 1000
        # Synthetic, low-volume 440Hz tone; validates transport without personal audio.
        tone = b''.join(
            struct.pack('<h', int(1000 * math.sin(2 * math.pi * 440 * i / 24000)))
            for i in range(sample_count)
        )
        # Split unaligned to exercise odd-byte PCM reassembly in the gateway.
        split = max(1, (len(tone) // 2) | 1)
        items = []
        if include_stt:
            items.append(('stt', 'MOCK: received microphone packets'))
        items.append(('text', self.text if text is None else text))
        if self.stall_after_chunks == 1:
            items.append(('audio', tone[:split]))
        else:
            items.extend([('audio', tone[:split]), ('audio', tone[split:]), ('done', None)])
        for event in items:
            await self.queue.put(event)

    async def trigger_wake_greeting(self, wake_word='Nemo', wake_id=''):
        _ = (wake_word, wake_id)
        if self.audio_delay_s > 0:
            await asyncio.sleep(self.audio_delay_s)
        self.greeting_count += 1
        await self._emit_mock_turn(text=self.greeting_text, tone_ms=120, include_stt=False)

    async def audio(self, pcm):
        if self.fail_audio_send:
            raise ProviderError('provider_send_failed')
        if self.audio_delay_s > 0:
            await asyncio.sleep(self.audio_delay_s)
        self.received += len(pcm)
        self.frame_count += 1
        if (
            self.listen_mode in ('auto', 'realtime')
            and self.auto_trigger_frames > 0
            and not self._auto_triggered
            and self.frame_count >= self.auto_trigger_frames
        ):
            self._auto_triggered = True
            self.received = 0
            self.frame_count = 0
            await self._emit_mock_turn()

    async def end(self):
        if self._auto_triggered:
            self._auto_triggered = False
            self.received = 0
            self.frame_count = 0
            return
        if not self.received:
            return
        self.received = 0
        self.frame_count = 0
        await self._emit_mock_turn()

    async def cancel_turn(self):
        self.received = 0
        self.frame_count = 0
        self._auto_triggered = False
        while not self.queue.empty():
            try:
                self.queue.get_nowait()
            except asyncio.QueueEmpty:
                break

    async def events(self):
        while True:
            yield await self.queue.get()

    async def close(self):
        self.closed = True
        await self.cancel_turn()


def wrap_pcm16_wav(pcm: bytes, sample_rate: int = 24000, channels: int = 1) -> bytes:
    """Wrap raw signed 16-bit little-endian PCM in a minimal RIFF/WAVE header."""
    byte_rate = sample_rate * channels * 2
    block_align = channels * 2
    data_size = len(pcm)
    header = struct.pack(
        '<4sI4s4sIHHIIHH4sI',
        b'RIFF',
        36 + data_size,
        b'WAVE',
        b'fmt ',
        16,
        1,
        channels,
        sample_rate,
        byte_rate,
        block_align,
        16,
        b'data',
        data_size,
    )
    return header + pcm


VOICE_PERSONAS = {
    'nemo_youthful_vi_v1': (
        'Nemo nói tiếng Việt miền Nam tự nhiên, ưu tiên cách phát âm Sài Gòn. '
        'Giữ giọng trẻ trung, sáng, tinh nghịch và rõ từng thanh điệu. '
        'Xưng Nemo hoặc mình. Dùng từ địa phương vừa phải và tránh giả giọng trẻ con.'
    ),
    'nemo_youthful_v1': (
        'Use a bright, youthful, playful voice with clear articulation and natural intonation. '
        'Keep Vietnamese tones clear and avoid squeaky or baby-talk pronunciation. '
        'When speaking Vietnamese, use a natural Southern Vietnamese accent, preferably Saigon. '
        'When speaking English, keep the same personality and use clear English.'
    ),
}


WAKE_LINES = {
    'Zephyr': ('Hí! Nemo đây nè!', 'Ơi, Nemo nghe nè!', 'Nemo đây! Chiến thôi!'),
    'Sadachbia': ('Ơi, Nemo nghe nè!', 'Có mặt! Kêu Nemo chi đó?', 'Mình đây, bạn nói đi.'),
}
DEFAULT_WAKE_LINES = ('Ơi, Nemo nghe nè!', 'Nemo đây nè!', 'Mình đây, bạn nói đi.')
ENGLISH_WAKE_LINES = ('Nemo here!', 'I’m listening!', 'Hey, I’m here!')


def audio_generation_config(model, voice, language):
    speech = {}
    if voice:
        speech['voiceConfig'] = {'prebuiltVoiceConfig': {'voiceName': voice}}
    if model == 'gemini-live-1':
        speech['languageCode'] = language
    config = {'responseModalities': ['AUDIO']}
    if speech:
        config['speechConfig'] = speech
    return config


async def synthesize_voice_preview(
    api_key: str, model: str, voice: str = '', language: str = 'vi-VN', persona: str = '',
    sample_text: str = '', output_transcript: list[str] | None = None,
    *, system_instruction: str | None = None,
) -> bytes:
    """Synthesize a short one-sentence Gemini voice preview sample as 24kHz mono WAV."""
    uri = (
        'wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.'
        'v1beta.GenerativeService.BidiGenerateContent'
    )
    prompt = sample_text or (
        'Hello! I am Nemo, your friendly desk robot. Nice to talk with you today.'
        if language == 'en-US'
        else 'Xin chào! Mình là Nemo, trợ lý robot để bàn của bạn. Rất vui được trò chuyện cùng bạn.'
    )
    instruction = (
        'Read the user text aloud verbatim, including every item before and after each pause. Do not add or omit words.'
        if sample_text else 'Read the exact user text aloud naturally in one short sentence. Do not add extra words.'
    )
    if persona in VOICE_PERSONAS:
        instruction += '\n\n' + VOICE_PERSONAS[persona]
    if system_instruction is not None:
        instruction = system_instruction
    pcm = bytearray()
    max_bytes = 24000 * 2 * 8
    try:
        async with connect(
            uri,
            additional_headers={'x-goog-api-key': api_key},
            open_timeout=8,
            max_size=2**20,
            max_queue=16,
        ) as ws:
            await ws.send(json.dumps({
                'setup': {
                    'model': f'models/{model}',
                    'generationConfig': audio_generation_config(model, voice, language),
                    'systemInstruction': {
                        'parts': [{
                            'text': instruction
                        }]
                    },
                    **({'outputAudioTranscription': {}} if output_transcript is not None else {}),
                }
            }))
            setup_msg = json.loads(await asyncio.wait_for(ws.recv(), timeout=8))
            if 'setupComplete' not in setup_msg:
                raise ProviderError('provider_setup_failed')
            await ws.send(json.dumps({
                'clientContent': {
                    'turns': [{
                        'role': 'user',
                        'parts': [{'text': prompt}],
                    }],
                    'turnComplete': True,
                }
            }))
            deadline = asyncio.get_running_loop().time() + 10.0
            while len(pcm) < max_bytes:
                rem = deadline - asyncio.get_running_loop().time()
                if rem <= 0:
                    break
                raw = await asyncio.wait_for(ws.recv(), timeout=rem)
                msg = json.loads(raw)
                content = msg.get('serverContent', {})
                if output_transcript is not None and content.get('outputTranscription', {}).get('text'):
                    output_transcript.append(content['outputTranscription']['text'])
                for part in content.get('modelTurn', {}).get('parts', []):
                    data = part.get('inlineData', {})
                    if data.get('data'):
                        pcm.extend(base64.b64decode(data['data'], validate=True))
                if content.get('turnComplete'):
                    break
    except InvalidStatus as exc:
        status = getattr(getattr(exc, 'response', None), 'status_code', 0) or 0
        raise ProviderError(_classify_http_status(status)) from None
    except ConnectionClosed as exc:
        rcvd = getattr(exc, 'rcvd', None)
        code = getattr(rcvd, 'code', None)
        reason = getattr(rcvd, 'reason', '') or str(exc)
        raise ProviderError(_classify_gemini_close(code, reason)) from None
    except TimeoutError:
        if not pcm:
            raise ProviderError('provider_timeout') from None
    if not pcm:
        raise ProviderError('preview_empty_audio')
    if len(pcm) % 2:
        pcm.append(0)
    return wrap_pcm16_wav(bytes(pcm[:max_bytes]), sample_rate=24000, channels=1)


class GeminiProvider:
    """Gemini Live BidiGenerateContent WebSocket adapter (server-side API key only)."""

    recreate_on_cancel = True

    def __init__(
        self, key, model='gemini-live-1', language='vi-VN', voice='',
        preset='vi_general', custom_prompt='', persona='', ssl_ctx=None,
    ):
        self.key = key
        self.model = model
        self.language = 'en-US' if preset == 'english_practice' else language
        self.voice = voice
        self.preset = preset
        self.custom_prompt = (custom_prompt or '').strip()[:500]
        self.persona = persona
        self.ssl_ctx = ssl_ctx
        self._wake_line_index = random.randrange(3)
        self.ws = None

    def set_listen_mode(self, mode):
        # Gemini Live uses server VAD by default; listen.stop also emits audioStreamEnd.
        _ = mode

    async def _send(self, payload, timeout=4.0):
        await asyncio.wait_for(self.ws.send(json.dumps(payload)), timeout=timeout)

    async def start(self):
        # Keep the API key strictly in the server-side header (never in the URL or logs).
        uri = (
            'wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.'
            'v1beta.GenerativeService.BidiGenerateContent'
        )
        try:
            connect_kwargs = {
                'additional_headers': {'x-goog-api-key': self.key},
                'open_timeout': 6,
                'max_size': 2**20,
                'max_queue': 16,
            }
            if self.ssl_ctx is not None:
                connect_kwargs['ssl'] = self.ssl_ctx
            self.ws = await connect(uri, **connect_kwargs)
            if self.preset == 'english_practice':
                instruction = (
                    'You are Nemo, a friendly English conversation practice partner on a desk robot. '
                    'Speak naturally in clear, concise English. Keep replies short (1-3 sentences). '
                    'Only correct grammar or pronunciation gently if the user asks. '
                    'You cannot control hardware in this pilot; do not claim to perform actions.'
                )
            else:
                instruction = (
                    'You are Nemo, a helpful desk robot. '
                    f'Use {self.language} by default, switch language when requested. '
                    'Keep answers brief. '
                    'You cannot control hardware in this pilot; do not claim to perform actions.'
                )
            if self.persona in VOICE_PERSONAS:
                instruction += '\n\n' + VOICE_PERSONAS[self.persona]
            if self.custom_prompt:
                instruction = f'{instruction}\n\nUser-defined role and style:\n{self.custom_prompt}'
            await self._send({
                'setup': {
                    'model': f'models/{self.model}',
                    'generationConfig': audio_generation_config(self.model, self.voice, self.language),
                    'systemInstruction': {
                        'parts': [{
                            'text': instruction
                        }]
                    },
                    'inputAudioTranscription': {},
                    'outputAudioTranscription': {},
                }
            })
            msg = json.loads(await asyncio.wait_for(self.ws.recv(), timeout=8))
        except InvalidStatus as exc:
            status = getattr(getattr(exc, 'response', None), 'status_code', 0) or 0
            raise ProviderError(_classify_http_status(status)) from None
        except ConnectionClosed as exc:
            rcvd = getattr(exc, 'rcvd', None)
            code = getattr(rcvd, 'code', None)
            reason = getattr(rcvd, 'reason', '') or str(exc)
            raise ProviderError(_classify_gemini_close(code, reason)) from None
        except TimeoutError:
            if self.ws is not None:
                try:
                    await asyncio.wait_for(self.ws.close(), timeout=1.0)
                except Exception:
                    pass
                self.ws = None
            raise ProviderError('provider_setup_timeout') from None
        if 'setupComplete' not in msg:
            raise ProviderError('provider_setup_failed')

    async def trigger_wake_greeting(self, wake_word='Nemo', wake_id=''):
        _ = (wake_word, wake_id)
        if self.language.startswith(('vi', 'en')):
            lines = (ENGLISH_WAKE_LINES if self.language.startswith('en')
                     else WAKE_LINES.get(self.voice, DEFAULT_WAKE_LINES))
            line = lines[self._wake_line_index % len(lines)]
            self._wake_line_index += 1
            accent = (' Use natural Southern Vietnamese.' if self.language.startswith('vi') else '')
            prompt = (
                '[WAKE_EVENT] You are Nemo, the desk companion. The user is not Nemo. '
                f'Say only this exact line, naturally in your persona, then listen:{accent} “{line}”'
            )
        else:
            prompt = (
                f'[WAKE_EVENT] You are Nemo, the desk companion. In {self.language}, '
                'say one short greeting in your persona, then listen. Never call the user Nemo.'
            )
        await self._send({
            'clientContent': {
                'turns': [{
                    'role': 'user',
                    'parts': [{'text': prompt}],
                }],
                'turnComplete': True,
            }
        })

    async def audio(self, pcm):
        await self._send({
            'realtimeInput': {
                'audio': {
                    'mimeType': 'audio/pcm;rate=16000',
                    'data': base64.b64encode(pcm).decode('ascii'),
                }
            }
        })

    async def end(self):
        await self._send({'realtimeInput': {'audioStreamEnd': True}})

    async def cancel_turn(self):
        await self.close()

    async def events(self):
        discard_interrupted_turn = False
        try:
            async for raw in self.ws:
                message = json.loads(raw)
                if 'goAway' in message:
                    raise ProviderError('provider_go_away')
                if 'usageMetadata' in message:
                    yield 'usage', message['usageMetadata']
                content = message.get('serverContent', {})
                if content.get('interrupted'):
                    discard_interrupted_turn = not content.get('turnComplete')
                    yield 'interrupted', None
                    continue
                if discard_interrupted_turn:
                    if content.get('turnComplete'):
                        discard_interrupted_turn = False
                    # Keep upstream transcription alive for the interrupting user.
                    if content.get('inputTranscription', {}).get('text'):
                        yield 'stt', content['inputTranscription']['text']
                    continue
                for key, event in [('inputTranscription', 'stt'), ('outputTranscription', 'text')]:
                    tx = content.get(key, {}).get('text')
                    if tx:
                        yield event, tx
                for part in content.get('modelTurn', {}).get('parts', []):
                    data = part.get('inlineData', {})
                    if data.get('data'):
                        mime = data.get('mimeType', '')
                        if not mime.startswith('audio/pcm') or ('rate=' in mime and 'rate=24000' not in mime):
                            raise ValueError('unexpected provider audio format')
                        yield 'audio', base64.b64decode(data['data'], validate=True)
                if content.get('turnComplete'):
                    yield 'done', None
        except ConnectionClosed as exc:
            rcvd = getattr(exc, 'rcvd', None)
            code = getattr(rcvd, 'code', None)
            reason = getattr(rcvd, 'reason', '') or str(exc)
            raise ProviderError(_classify_gemini_close(code, reason)) from None

    async def close(self):
        if self.ws:
            ws, self.ws = self.ws, None
            await ws.close(code=1000)
