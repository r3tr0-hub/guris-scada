#!/usr/bin/env python3
"""Build the three isolated Windows workers next to the SCADA executable."""
import argparse
import pathlib
import shutil
import subprocess
import sys

from videojet.build import build as build_videojet

ROOT = pathlib.Path(__file__).resolve().parent


def build(zig, output_dir):
    output_dir = output_dir.resolve()
    for module, name, libraries in (
        ('usb', 'Export', ['-lbcrypt']),
        ('labels', 'Label', ['-Wno-unused-function', '-lgdi32', '-lwinspool', '-luser32', '-lws2_32']),
    ):
        output = output_dir / module / (name + '.exe')
        output.parent.mkdir(exist_ok=True, parents=True)
        subprocess.run(zig + [
            'cc', '-target', 'x86_64-windows-gnu', '-std=c11', '-O2', '-Wall', '-Wextra',
            '-s', name + '.c', '-o', str(output), *libraries,
        ], cwd=ROOT / module, check=True)
        print('Built: ' + str(output))
    # ZBC2 is x86. Its separate process must not inherit the x64 target above.
    videojet = output_dir / 'videojet' / 'Videojet.exe'
    build_videojet(zig, videojet)
    print('Built: ' + str(videojet))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--zig', default=shutil.which('zig'))
    parser.add_argument('--output-dir', type=pathlib.Path, default=ROOT)
    args = parser.parse_args()
    zig = [str(pathlib.Path(shutil.which(args.zig) or args.zig).resolve())] if args.zig else [sys.executable, '-m', 'ziglang']
    if subprocess.check_output(zig + ['version'], text=True).strip() != '0.13.0':
        parser.error('Expected Zig 0.13.0')
    build(zig, args.output_dir)
