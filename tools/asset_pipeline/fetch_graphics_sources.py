#!/usr/bin/env python3
"""Fetch the exact SVG/GIPHY inputs listed in the graphics source manifests.

Run explicitly from the repository root. No API keys or background crawling.
GIPHY files remain in .cache; this does not grant redistribution rights.
"""
import hashlib
import json
from pathlib import Path
import urllib.request

ROOT = Path(__file__).resolve().parents[2]


def fetch(url: str, target: Path, expected: str) -> None:
    if target.is_file() and hashlib.sha256(target.read_bytes()).hexdigest() == expected:
        return
    request = urllib.request.Request(url, headers={'User-Agent': 'Deskbot-Graphics-Research/1.0'})
    with urllib.request.urlopen(request, timeout=40) as response:
        data = response.read(20 * 1024 * 1024 + 1)
    if len(data) > 20 * 1024 * 1024 or hashlib.sha256(data).hexdigest() != expected:
        raise ValueError(f'Source changed or exceeds budget: {target.name}')
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data)


if __name__ == '__main__':
    assets = ROOT / 'assets/graphics'
    for icon in json.loads((assets / 'icon-sources.json').read_text())['icons']:
        fetch(icon['url'], assets / icon['file'], icon['sha256'])
    for gif in json.loads((assets / 'giphy-sources.json').read_text())['items']:
        fetch(gif['download_url'], ROOT / gif['cache_file'], gif['sha256'])
    print('Verified/fetched SVG and GIPHY sources from the pinned catalog.')
