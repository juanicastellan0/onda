#!/usr/bin/env python3
"""Keys work as soon as the window has the focus, before any click."""
import ctypes as c
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

repo = Path(__file__).resolve().parent.parent
if '--inside' not in sys.argv:
    sys.exit(subprocess.run(['xvfb-run', '-a', '-s', '-screen 0 1366x768x24', sys.executable, __file__, '--inside'], timeout=50).returncode)

x, xtest = c.CDLL('libX11.so.6'), c.CDLL('libXtst.so.6')
x.XOpenDisplay.restype = c.c_void_p
x.XDefaultRootWindow.restype = x.XStringToKeysym.restype = c.c_ulong
display = c.c_void_p(x.XOpenDisplay(None))


def main_window():
    root, parent, children, count = c.c_ulong(), c.c_ulong(), c.POINTER(c.c_ulong)(), c.c_uint()
    x.XQueryTree(display, c.c_ulong(x.XDefaultRootWindow(display)), c.byref(root), c.byref(parent), c.byref(children), c.byref(count))
    for i in range(count.value):
        position, size = [c.c_int(), c.c_int()], [c.c_uint() for _ in range(4)]
        x.XGetGeometry(display, c.c_ulong(children[i]), c.byref(root), *map(c.byref, position), *map(c.byref, size))
        if size[0].value >= 720:
            return children[i]


def wait(condition):
    for _ in range(100):
        if condition():
            return True
        time.sleep(.1)
    return False


with tempfile.TemporaryDirectory(prefix='onda-keys-') as temporary:
    root = Path(temporary)
    settings = root / 'config/onda/settings.json'
    settings.parent.mkdir(parents=True)
    settings.write_text(json.dumps({'volume': 0, 'panel': 'none', 'queue': []}))
    env = dict(os.environ, XDG_CONFIG_HOME=str(root / 'config'), XDG_CACHE_HOME=str(root / 'cache'), XDG_RUNTIME_DIR=str(root))
    app = subprocess.Popen([str(repo / 'build/onda_artefacts/Release/Onda')], env=env)
    try:
        assert wait(main_window), 'no window'
        time.sleep(1)  # JUCE replaces its first window while it starts.
        x.XSetInputFocus(display, c.c_ulong(main_window()), 1, c.c_ulong(0))
        x.XSync(display, 0)
        time.sleep(.3)
        code = x.XKeysymToKeycode(display, c.c_ulong(x.XStringToKeysym(b'c')))
        for down in (1, 0):
            xtest.XTestFakeKeyEvent(display, code, down, c.c_ulong(0))
        x.XSync(display, 0)
        assert wait(lambda: json.loads(settings.read_text() or '{}').get('panel') == 'queue'), 'the key did nothing'
    finally:
        app.terminate()
        app.wait(10)
print('PASS keys work before the first click')
