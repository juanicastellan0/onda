#!/usr/bin/env python3
"""Integration test: isolated XDG dirs; never touches the user's associations."""
import configparser
import os
from pathlib import Path
import subprocess
import tempfile

repo = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix='onda-install-test-') as temporary:
    root = Path(temporary)
    data, config = root / 'data', root / 'config'
    (data / 'applications').mkdir(parents=True)
    config.mkdir()
    (data / 'applications/before.desktop').write_text(
        '[Desktop Entry]\nType=Application\nName=Before\nExec=/usr/bin/true %F\nMimeType=audio/mpeg;video/mp4;video/webm;\n')
    mimeapps = config / 'mimeapps.list'
    mimeapps.write_text('[Default Applications]\naudio/mpeg=before.desktop;\nvideo/mp4=before.desktop;\nvideo/vnd.mpegurl=before.desktop;\n')
    env = dict(os.environ, XDG_DATA_HOME=str(data), XDG_CONFIG_HOME=str(config), ONDA_BIN_DIR=str(root / 'bin'))

    def run(*args):
        result = subprocess.run(args, env=env, text=True, capture_output=True)
        if result.returncode:
            print(result.stdout, result.stderr)
            result.check_returncode()
        return result.stdout.strip()

    def register(*args):
        print(run('python3', str(repo / 'scripts/register.py'), *args))

    def current(mime):
        return run('xdg-mime', 'query', 'default', mime)

    run('update-desktop-database', str(data / 'applications'))
    assert current('audio/mpeg') == 'before.desktop'
    register('--no-default')
    assert current('audio/mpeg') == 'before.desktop', 'normal install changed defaults'
    register('--default')
    for mime in ('audio/mpeg', 'audio/flac', 'audio/mp4', 'audio/ogg', 'audio/vnd.wave', 'video/mp4', 'video/x-matroska',
                 'video/webm', 'video/quicktime', 'video/vnd.avi', 'application/x-matroska'):
        assert current(mime) == 'onda.desktop', mime
    assert current('video/vnd.mpegurl') == 'before.desktop', 'playlists are not films'
    assert (root / 'bin/onda').is_symlink()
    register('--uninstall')
    for mime in ('audio/mpeg', 'video/mp4'):
        assert current(mime) == 'before.desktop', 'uninstall failed to restore previous player'
    assert not (data / 'applications/onda.desktop').exists()
    # Without an explicit choice before, the desktop must go back to its own.
    assert current('video/webm') == 'before.desktop' and 'onda.desktop' not in mimeapps.read_text()
    register('--default')
    ini = configparser.ConfigParser(interpolation=None)
    ini.optionxform = str
    ini.read(mimeapps)
    ini['Default Applications']['audio/mpeg'] = 'before.desktop;'
    with mimeapps.open('w') as stream:
        ini.write(stream, space_around_delimiters=False)
    register('--uninstall')
    assert current('audio/mpeg') == 'before.desktop', 'uninstall overwrote a later user choice'
    print('PASS installation, MIME associations, rollback, preservation of later user choices')
