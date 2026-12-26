"""Native libopus ctypes wrapper and Deskbot binary WebSocket framing (v1/v2/v3)."""
import ctypes as C
import ctypes.util
import os
import struct


def load_opus():
    candidates = [
        os.getenv('OPUS_LIB'),
        ctypes.util.find_library('opus'),
        'libopus.so.0',
        '/opt/homebrew/opt/opus/lib/libopus.dylib',
        '/usr/local/opt/opus/lib/libopus.dylib',
    ]
    for path in candidates:
        if path:
            try:
                return C.CDLL(path)
            except OSError:
                pass
    raise RuntimeError('libopus not found: install opus (brew install opus) or set OPUS_LIB')


lib = load_opus()
P = C.c_void_p
I = C.c_int32
S = C.POINTER(C.c_int16)
B = C.POINTER(C.c_ubyte)
for name, args, ret in [
    ('opus_decoder_create', [I, C.c_int, C.POINTER(C.c_int)], P),
    ('opus_decoder_destroy', [P], None),
    ('opus_decode', [P, B, I, S, C.c_int, C.c_int], C.c_int),
    ('opus_encoder_create', [I, C.c_int, C.c_int, C.POINTER(C.c_int)], P),
    ('opus_encoder_destroy', [P], None),
    ('opus_encode', [P, S, C.c_int, B, I], C.c_int),
]:
    fn = getattr(lib, name)
    fn.argtypes, fn.restype = args, ret


class Codec:
    def __init__(self, sample_rate, encode):
        self.rate, self.encode_mode = sample_rate, encode
        err = C.c_int()
        self.ptr = (lib.opus_encoder_create(sample_rate, 1, 2048, C.byref(err)) if encode
                    else lib.opus_decoder_create(sample_rate, 1, C.byref(err)))
        if not self.ptr or err.value:
            raise RuntimeError(f'Opus initialization failed: {err.value}')

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def close(self):
        if self.ptr:
            (lib.opus_encoder_destroy if self.encode_mode else lib.opus_decoder_destroy)(self.ptr)
            self.ptr = None

    def encode(self, pcm):
        if not self.ptr or not self.encode_mode or len(pcm) % 2:
            raise ValueError('invalid encoder input')
        n = len(pcm) // 2
        if n not in [self.rate * x // 1000 for x in (5, 10, 20, 40, 60)]:
            raise ValueError('unsupported frame size')
        samples = (C.c_int16 * n).from_buffer_copy(pcm)
        buf = (C.c_ubyte * 4000)()
        out = lib.opus_encode(self.ptr, samples, n, buf, len(buf))
        if out < 0:
            raise ValueError(f'Opus encode error {out}')
        return bytes(buf[:out])

    def decode(self, packet):
        if not self.ptr or self.encode_mode or not 0 < len(packet) <= 4000:
            raise ValueError('invalid Opus packet')
        inp = (C.c_ubyte * len(packet)).from_buffer_copy(packet)
        max_samples = self.rate * 120 // 1000
        out = (C.c_int16 * max_samples)()
        n = lib.opus_decode(self.ptr, inp, len(packet), out, max_samples, 0)
        if n < 0:
            raise ValueError(f'Opus decode error {n}')
        return C.string_at(out, n * 2)


def unpack_frame(version, packet):
    if version == 2:
        if len(packet) < 16:
            raise ValueError('short v2 header')
        v, typ, reserved, _ts, length = struct.unpack('!HHIII', packet[:16])
        if v != 2 or typ != 0 or reserved != 0 or length != len(packet) - 16:
            raise ValueError('invalid v2 header')
        packet = packet[16:]
    elif version == 3:
        if len(packet) < 4:
            raise ValueError('short v3 header')
        typ, reserved, length = struct.unpack('!BBH', packet[:4])
        if typ != 0 or reserved != 0 or length != len(packet) - 4:
            raise ValueError('invalid v3 header')
        packet = packet[4:]
    elif version != 1:
        raise ValueError('unsupported protocol version')
    if not 0 < len(packet) <= 4000:
        raise ValueError('invalid payload length')
    return packet


def pack_frame(version, packet, timestamp=0):
    if version == 1:
        return packet
    if version == 2:
        return struct.pack('!HHIII', 2, 0, 0, timestamp & 0xffffffff, len(packet)) + packet
    if version == 3:
        return struct.pack('!BBH', 0, 0, len(packet)) + packet
    raise ValueError('unsupported protocol version')
