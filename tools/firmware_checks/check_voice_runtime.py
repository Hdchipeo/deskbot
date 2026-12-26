#!/usr/bin/env python3
"""Check complete Deskbot serial captures, one boot per file. Do not export speech or credentials."""
import argparse
import json
from pathlib import Path
import re
import sys


def analyze(path):
    log = re.sub(r"\x1b\[[0-9;]*m", "", path.read_text(errors="replace"))
    errors = []
    for name, pattern in {
        "unexpected reset": r"Guru Meditation|Brownout detector|abort\(\)|Backtrace:|Stack overflow",
        "UDP send": r"EspUdp: Send failed",
        "I2S": r"i2s_common: i2s_channel_|I2S_IF: .*failed",
        "audio sequence gap": r"MQTT: Received audio packet with wrong sequence",
    }.items():
        if re.search(pattern, log):
            errors.append(name)
    if len(re.findall(r"^rst:", log, re.M)) > 1:
        errors.append("multiple boots")
    for expected in ("Opus stack: 24576 B in PSRAM", "Set input enable to true",
                     "12 lines, double_buf=true", "ELF file SHA256:"):
        if expected not in log:
            errors.append("missing " + expected)
    heap = [tuple(map(int, m)) for m in re.findall(
        r"free sram: (\d+) minimal sram: (\d+) DMA free=(\d+) min=(\d+) largest=(\d+)", log)]
    if not heap:
        errors.append("missing heap telemetry")
    wakes = re.split(r"Custom wake word detected: [^\n]*\bNEMO\b", log)[1:]
    if not wakes:
        errors.append("no Nemo detection")
    packets = responses = local_wakes = 0
    for number, session in enumerate(wakes, 1):
        prefix = f"wake {number}: "
        encoded = re.findall(r"Encode wake word opus (\d+) packets", session)
        sent = re.findall(r"Wake audio sent=(\d+) failed=(\d+)", session)
        local = "Nemo microphone ready (local wake)" in session
        if local:
            local_wakes += 1
            if encoded or sent or "Encoded wake word into" in session:
                errors.append(prefix + "unexpected wake-word audio")
        elif len(encoded) != 1 or sent != [(encoded[0], "0")] or int(encoded[0]) == 0:
            errors.append(prefix + "local microphone not ready or incomplete legacy wake audio")
        else:
            packets += int(encoded[0])
        tts = session.count("TTS stop received")
        responses += tts
        if tts < 2 or "speaking -> listening" not in session or "speaking -> idle" not in session:
            errors.append(prefix + "missing multi-turn playback or return to idle")
    return {
        "capture": path.name,
        "elf": next(iter(re.findall(r"ELF file SHA256:\s+([0-9a-f]+)", log)), None),
        "nemo_sessions": len(wakes),
        "wake_packets": packets,
        "local_wakes": local_wakes,
        "tts_stops": responses,
        "min_internal_bytes": min((row[1] for row in heap), default=None),
        "min_dma_bytes": min((row[3] for row in heap), default=None),
        "smallest_observed_largest_dma_block": min((row[4] for row in heap), default=None),
        "duplicate_or_old_packets": log.count("Received duplicate/old audio sequence"),
        "tls_handshake_errors": log.count("mbedtls_ssl_handshake returned"),
        "errors": errors,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", nargs="+", type=Path)
    results = [analyze(path) for path in parser.parse_args().logs]
    print(json.dumps(results, indent=2))
    sys.exit(int(any(row["errors"] for row in results)))
