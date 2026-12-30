#!/usr/bin/env python3
"""Navigate real folders and play real audio through the embedded GUI browser."""
import argparse
import math
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import wave

repo = Path(__file__).resolve().parent.parent
parser = argparse.ArgumentParser()
parser.add_argument('--screenshot', type=Path, default=repo / 'build/test-artifacts/browser.png')
args = parser.parse_args()
args.screenshot.parent.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='onda-browser-') as temporary:
    task_dir = Path(temporary)
    root = task_dir / 'biblioteca con espacios'
    album = root / 'Album'
    album.mkdir(parents=True)
    (root / 'Empty').mkdir()
    (root / 'notes.txt').write_text('This must not appear in the audio browser.')
    (album / 'notes.json').write_text('{}')
    song = album / 'Canción de prueba.wav'
    rate = 24000
    with wave.open(str(song), 'wb') as output:
        output.setparams((2, 2, rate, 0, 'NONE', 'not compressed'))
        samples = bytearray()
        for frame in range(rate * 4):
            t = frame / rate
            value = int(9000 * math.sin(2 * math.pi * 440 * t) * (.55 + .45 * math.sin(t * 4) ** 2))
            samples.extend(struct.pack('<hh', value, value))
        output.writeframes(samples)
    (root / 'Vista previa.wav').write_bytes(song.read_bytes())
    env = dict(os.environ, XDG_CONFIG_HOME=str(task_dir / 'config'), XDG_CACHE_HOME=str(task_dir / 'cache'), G_DEBUG='fatal-warnings')
    subprocess.run(['xvfb-run', '-a', str(repo / 'build/onda_artefacts/Release/Onda'),
                    '--browser-smoke-test', str(root), str(args.screenshot.resolve())], env=env, check=True, timeout=30)
    assert args.screenshot.stat().st_size > 1000
    print('PASS default folder, async listing, audio filter, navigation, add, playback, empty/missing folders, queue tabs')
