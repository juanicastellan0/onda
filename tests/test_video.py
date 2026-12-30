#!/usr/bin/env python3
"""Play a generated film with subtitles in the real window: picture, seeking, views, full screen."""
import os
from pathlib import Path
import subprocess
import tempfile

repo = Path(__file__).resolve().parent.parent
shots = repo / 'build/test-artifacts'
shots.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='onda-video-') as temporary:
    root = Path(temporary)
    film = root / 'Película de prueba.mkv'
    subprocess.run(['gst-launch-1.0', '-q', 'matroskamux', 'name=m', '!', 'filesink', f'location={film}',
                    'videotestsrc', 'num-buffers=250', 'pattern=smpte', '!', 'video/x-raw,width=640,height=360,framerate=25/1', '!',
                    'videoconvert', '!', 'x264enc', 'speed-preset=ultrafast', 'key-int-max=50', '!', 'queue', '!', 'm.',
                    'audiotestsrc', 'num-buffers=1000', 'samplesperbuffer=480', 'wave=ticks', '!', 'audio/x-raw,rate=48000,channels=2', '!',
                    'audioconvert', '!', 'opusenc', '!', 'queue', '!', 'm.'], check=True, timeout=30)
    film.with_suffix('.es.srt').write_text(''.join(
        f'{i + 1}\n00:00:0{i},000 --> 00:00:0{i},950\n<i>¿Qué pasó anoche?</i>\nLínea número {i + 1}\n\n' for i in range(9)))
    env = dict(os.environ, XDG_CONFIG_HOME=str(root / 'config'), XDG_CACHE_HOME=str(root / 'cache'))
    subprocess.run(['xvfb-run', '-a', '-s', '-screen 0 1366x768x24', str(repo / 'build/onda_artefacts/Release/Onda'),
                    '--film-smoke-test', str(film), str(shots / 'film.png')], env=env, check=True, timeout=40)
    print('PASS film picture, subtitles, exact seek, waveform view, every window size, full screen controls')
