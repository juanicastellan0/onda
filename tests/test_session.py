#!/usr/bin/env python3
"""Restart Onda with an unplugged drive and output: nothing saved may be lost."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import wave

repo = Path(__file__).resolve().parent.parent
binary = repo / 'build/onda_artefacts/Release/Onda'
if '--inside-xvfb' not in sys.argv:
    raise SystemExit(subprocess.run(['xvfb-run', '-a', sys.executable, __file__, '--inside-xvfb'], timeout=60).returncode)

with tempfile.TemporaryDirectory(prefix='onda-session-') as temporary:
    root = Path(temporary)
    runtime = root / 'run'
    runtime.mkdir(mode=0o700)
    songs = [root / f'{name}.wav' for name in ('missing', 'first', 'second')]
    for song in songs[1:]:
        with wave.open(str(song), 'wb') as output:
            output.setparams((1, 2, 24000, 0, 'NONE', 'not compressed'))
            output.writeframes(bytes(2 * 24000 * 5))
    settings = root / 'config/onda/settings.json'
    settings.parent.mkdir(parents=True)
    system_runtime = os.environ.get('XDG_RUNTIME_DIR', '')
    env = dict(os.environ, XDG_CONFIG_HOME=str(root / 'config'), XDG_CACHE_HOME=str(root / 'cache'), XDG_RUNTIME_DIR=str(runtime))
    if system_runtime:
        env.setdefault('PULSE_SERVER', f'unix:{system_runtime}/pulse/native')
        env.setdefault('PIPEWIRE_RUNTIME_DIR', system_runtime)

    for current in (1, 0):  # A track that exists, then the one that is missing.
        saved = {'volume': 0, 'output': 'unplugged-output', 'shuffle': True, 'repeat': 2, 'panel': 'queue',
                 'current': current, 'queue': [str(song) for song in songs]}
        settings.write_text(json.dumps(saved))
        before = settings.stat().st_mtime_ns
        app = subprocess.Popen([str(binary)], env=env)
        try:
            deadline = time.monotonic() + 8
            while settings.stat().st_mtime_ns == before:
                assert time.monotonic() < deadline, 'settings were not written after start'
                time.sleep(.05)
            time.sleep(1.5)
            assert app.poll() is None, 'the window must stay open'
            restored = json.loads(settings.read_text())
            for key, value in saved.items():
                assert restored[key] == value, f'{key}: expected {value}, got {restored[key]}'
        finally:
            app.kill()
            app.wait()
    print('PASS missing files keep their place, the current track is the same, the unplugged output is remembered')
