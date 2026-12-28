#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""The picture for another program (tools/host_picture.h).

Runs the host without a screen, with Notepad on a clone of setup's drive C:,
and is the viewer: it makes the file, counts `alive` and reads the frames.
The host must write the Windows screen into the file, install no menu, and end
by itself after the viewer stops counting. A file without the magic number and
a file that is not there must end it too.

    build/analysis-venv/bin/python tools/test_picture_file_host.py [--host PATH]
"""
from pathlib import Path
import argparse
import mmap
import os
import struct
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT)]
parser = argparse.ArgumentParser()
parser.add_argument('--host', type=Path, help='a host that is already built')
args = parser.parse_args()
if sys.platform != 'darwin':
    print('SKIP: the picture file is the macOS host\'s (tools/neo98_host.cpp)')
    sys.exit(77)
windows = Path(os.environ.get('NEO98_WIN98_ROOT', ''))
if not os.environ.get('NEO98_WIN98_ROOT') or not (windows / 'WINDOWS').is_dir():
    print('SKIP: NEO98_WIN98_ROOT names no Windows 98 drive')
    sys.exit(77)
if args.host:
    host = args.host.resolve()
else:
    from native_app import build_host
    host = Path(build_host())

MAGIC, PIXELS, ROOM = 0x4E393850, 4096, 1024 * 768 * 4


def start(folder, picture):
    env = {k: v for k, v in os.environ.items() if not k.startswith('NEO98_HOST')}
    env.update(SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', NEO98_PICTURE_FILE=str(picture),
               NEO98_SETTINGS_DIR=str(folder / 'settings'), NEO98_LOG_DIR=str(folder / 'logs'), NEO98_HOST_DEADLINE='60')
    return subprocess.Popen(
        [str(host), '-', r'C:\WINDOWS\FONTS\VGAFIX.FON', '--system-tree', str(folder / 'c'), '--drive-c', str(folder / 'c'),
         '--offline', '--no-microphone', '--quiet', '--crash-report-dir', str(folder / 'reports'), '--desktop', '800x600',
         '--exe', r'C:\WINDOWS\NOTEPAD.EXE'], env=env, stdout=open(folder / 'log', 'ab'), stderr=subprocess.STDOUT)


def ends(process, seconds):
    try:
        process.wait(seconds)
        return True
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
        return False


with tempfile.TemporaryDirectory(prefix='neo98-picture-') as name:
    folder = Path(name)
    subprocess.run(['/bin/cp', '-c', '-R', str(windows), str(folder / 'c')], check=True)
    picture = folder / 'picture'
    with open(picture, 'wb') as file:
        file.write(struct.pack('<II', MAGIC, ROOM))
        file.truncate(PIXELS + 2 * ROOM)
    process = start(folder, picture)
    with open(picture, 'r+b') as file, mmap.mmap(file.fileno(), 0) as view:
        white, size, end = 0, None, time.monotonic() + 30
        # Notepad's white page is the proof that a real frame arrived.
        while white < 20000 and time.monotonic() < end and process.poll() is None:
            alive, frame = struct.unpack_from('<II', view, 8)
            struct.pack_into('<I', view, 8, alive + 1)
            if frame:
                size = struct.unpack_from('<II', view, 16 + (frame & 1) * 8)
                at = PIXELS + (frame & 1) * ROOM
                pixels = view[at:at + size[0] * size[1] * 4]
                white = sum(pixels[i:i + 3] == b'\xff\xff\xff' for i in range(0, len(pixels), 4))
            time.sleep(0.05)
    log = (folder / 'log').read_text(errors='replace')
    assert size == (800, 600), (size, log[-2000:])
    assert white >= 20000, (white, log[-2000:])
    assert process.poll() is None, 'the host ended while the viewer was there'
    stopped = time.monotonic()
    assert ends(process, 15), 'the host goes on without a viewer'
    waited = time.monotonic() - stopped
    assert waited > 3, waited
    assert 'the viewer has gone' in (folder / 'log').read_text(errors='replace')
    picture.write_bytes(bytes(PIXELS + 2 * ROOM))
    assert ends(start(folder, picture), 20), 'a file without the magic number'
    picture.unlink()
    assert ends(start(folder, picture), 20), 'no file'
print(f'PICTURE FILE PASS frame 800x600, the host ended {waited:.1f} s after the viewer')
