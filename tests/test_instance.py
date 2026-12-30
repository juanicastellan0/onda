#!/usr/bin/env python3
"""Launch Onda several times: files must reach the first window, with isolated settings."""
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

with tempfile.TemporaryDirectory(prefix='onda-instance-') as temporary:
    root = Path(temporary)
    music = root / 'música con espacios'
    runtime = root / 'run'
    music.mkdir()
    runtime.mkdir(mode=0o700)
    songs = [music / name for name in ('uno.wav', 'Canción "dos".wav', "'tres.wav")]
    for song in songs:
        with wave.open(str(song), 'wb') as output:
            output.setparams((1, 2, 24000, 0, 'NONE', 'not compressed'))
            output.writeframes(bytes(2 * 24000 * 5))
    system_runtime = os.environ.get('XDG_RUNTIME_DIR', '')
    env = dict(os.environ, XDG_CONFIG_HOME=str(root / 'config'), XDG_CACHE_HOME=str(root / 'cache'), XDG_RUNTIME_DIR=str(runtime))
    if system_runtime:  # Only the instance socket is isolated; audio still uses the session.
        env.setdefault('PULSE_SERVER', f'unix:{system_runtime}/pulse/native')
        env.setdefault('PIPEWIRE_RUNTIME_DIR', system_runtime)
    settings = root / 'config/onda/settings.json'

    def queue():
        try:
            return json.loads(settings.read_text())['queue']
        except (OSError, ValueError):
            return None

    def wait_for_queue(expected, what):
        expected = [str(path) for path in expected]
        deadline = time.monotonic() + 8
        while queue() != expected:
            assert time.monotonic() < deadline, f'{what}: expected {expected}, got {queue()}'
            time.sleep(.05)

    def launch(*args):
        return subprocess.run([str(binary), *map(str, args)], env=env, cwd=music, timeout=10).returncode

    first = subprocess.Popen([str(binary), str(songs[0])], env=env, cwd='/')
    try:
        # Immediately, while the first window may still be starting.
        time.sleep(.1)
        assert launch(songs[1]) == 0
        wait_for_queue([songs[1]], 'file opened during startup')
        assert launch('uno.wav', songs[2].name) == 0
        wait_for_queue([songs[0], songs[2]], 'relative paths use the directory of the new launch')
        assert launch(songs[1].as_uri()) == 0
        wait_for_queue([songs[1]], 'file URI')
        assert launch() == 0
        time.sleep(.3)
        assert queue() == [str(songs[1])], 'launch without files must keep the queue'
        assert first.poll() is None, 'the first window must stay open'
        first.kill()  # Crash: the stale socket must not prevent the next start.
        first.wait()
        assert (runtime / 'onda.sock').exists()
        first = subprocess.Popen([str(binary), str(songs[2])], env=env, cwd='/')
        wait_for_queue([songs[2]], 'start after a crash')
        assert first.poll() is None
    finally:
        first.kill()
        first.wait()
    print('PASS files, relative paths, URIs and quotes reach the first window; startup race; recovery after a crash')
