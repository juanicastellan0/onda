#!/usr/bin/env python3
"""Install only for the current user; save and conditionally restore audio and video associations."""
import argparse
import configparser
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--default', action='store_true')
parser.add_argument('--no-default', action='store_true')
parser.add_argument('--uninstall', action='store_true')
args = parser.parse_args()
repo = Path(__file__).resolve().parent.parent
data = Path(os.environ.get('XDG_DATA_HOME', Path.home() / '.local/share'))
config = Path(os.environ.get('XDG_CONFIG_HOME', Path.home() / '.config'))
bin_dir = Path(os.environ.get('ONDA_BIN_DIR', Path.home() / '.local/bin'))
app = data / 'onda'
desktop = data / 'applications/onda.desktop'
icon = data / 'icons/hicolor/scalable/apps/onda.svg'
backup = app / 'previous-defaults.json'

def query(mime):
    # GIO is what GNOME actually uses. xdg-utils 1.1.3 misreads quoted Exec paths.
    if shutil.which('gio'):
        result = subprocess.run(['gio', 'mime', mime], env=dict(os.environ, LC_ALL='C'), text=True, capture_output=True, check=True)
        for line in result.stdout.splitlines():
            if line.startswith('Default application for ') and ': ' in line:
                return line.rsplit(': ', 1)[1].strip()
        return ''
    return subprocess.check_output(['xdg-mime', 'query', 'default', mime], text=True).strip()

def read_ini(path):
    ini = configparser.ConfigParser(interpolation=None, strict=False, delimiters=('=',))
    ini.optionxform = str
    if path.exists():
        ini.read(path)
    return ini

def update_associations(defaults):
    # The desktop-specific file can override mimeapps.list. Update it only if present.
    paths = [config / 'mimeapps.list']
    for location in (config, data / 'applications'):
        for path in location.glob('*mimeapps.list'):
            if path not in paths:
                paths.append(path)
    for path in paths:
        ini = read_ini(path)
        if not ini.has_section('Default Applications'):
            ini.add_section('Default Applications')
        for mime, target in defaults.items():
            if target:
                ini['Default Applications'][mime] = target.rstrip(';') + ';'
            elif ini['Default Applications'].get(mime, '').startswith('onda.desktop'):
                ini.remove_option('Default Applications', mime)
        path.parent.mkdir(parents=True, exist_ok=True)
        temporary = path.with_suffix('.onda-tmp')
        with temporary.open('w') as stream:
            ini.write(stream, space_around_delimiters=False)
        temporary.replace(path)

def refresh():
    subprocess.run(['update-desktop-database', str(data / 'applications')], check=True)

if args.uninstall:
    if backup.exists():
        previous = json.loads(backup.read_text())
        update_associations({mime: value for mime, value in previous.items() if query(mime) == 'onda.desktop'})
    for path in (desktop, icon, bin_dir / 'onda'):
        path.unlink(missing_ok=True)
    if app.exists():
        shutil.rmtree(app)
    refresh()
    print('Onda desinstalado. Se restauraron las asociaciones anteriores que seguían usando Onda.')
    raise SystemExit(0)

source = repo / 'build/onda_artefacts/Release/Onda'
if not source.is_file():
    raise SystemExit('Falta el ejecutable. Ejecutá scripts/install.sh para compilar primero.')
for directory in (app, desktop.parent, icon.parent, bin_dir):
    directory.mkdir(parents=True, exist_ok=True)
temporary = app / '.Onda.new'
shutil.copy2(source, temporary)
temporary.replace(app / 'Onda')
shutil.copy2(repo / 'packaging/onda.svg', icon)
launcher = bin_dir / 'onda'
if launcher.is_symlink() or launcher.exists():
    launcher.unlink()
launcher.symlink_to(app / 'Onda')

known_types = Path('/usr/share/mime/types').read_text().split()
# Containers registered outside audio/ and video/. A playlist is not a film.
mime_types = sorted({mime for mime in known_types if mime.startswith(('audio/', 'video/')) and not (mime.startswith('video/') and 'mpegurl' in mime)} |
                    {'application/ogg', 'application/x-ogg', 'application/x-flac', 'application/x-matroska', 'application/mxf',
                     'application/vnd.ms-asf', 'application/vnd.rn-realmedia', 'application/x-extension-mp4', 'application/x-flash-video'})
# Ask before registering Onda: afterwards the desktop may already answer with Onda itself.
# An empty value means there was no choice to restore, so the desktop goes back to its own.
previous = json.loads(backup.read_text()) if backup.exists() else {}
if args.default and not args.no_default:
    previous = {mime: '' if value == 'onda.desktop' else value
                for mime, value in ({mime: query(mime) for mime in mime_types if mime not in previous} | previous).items()}
executable = str(app / 'Onda')
if not re.fullmatch(r'[/A-Za-z0-9_.+-]+', executable):
    executable = '"' + executable.replace('\\', '\\\\').replace('"', '\\"').replace('`', '\\`').replace('$', '\\$') + '"'
desktop.write_text('[Desktop Entry]\nType=Application\nName=Onda\nGenericName=Reproductor de música y video\n'
                   'Comment=Música y video locales con forma de onda y selector de salida\n'
                   f'Exec={executable} %F\nIcon=onda\nTerminal=false\n'
                   'Categories=AudioVideo;Audio;Video;Music;Player;\nStartupWMClass=Onda\n'
                   f'MimeType={";".join(mime_types)};\n')
subprocess.run(['desktop-file-validate', str(desktop)], check=True)
refresh()
if args.default and not args.no_default:
    backup.write_text(json.dumps(previous, indent=2) + '\n')
    update_associations({mime: 'onda.desktop' for mime in mime_types})
    failed = [mime for mime in mime_types if query(mime) != 'onda.desktop']
    if failed:
        raise SystemExit('No se pudo verificar la asociación de: ' + ', '.join(failed))
    print(f'Onda instalado y verificado como predeterminado para {len(mime_types)} tipos de audio y video.')
else:
    print('Onda instalado. Para asociar audio y video: scripts/install.sh --no-build --default')
print(f'Ejecutable: {app / "Onda"}')
