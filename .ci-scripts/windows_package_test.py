#!/usr/bin/env python3
"""Check the Windows archive layout with a small versioned installation."""
import os
import pathlib
import shutil
import subprocess
import tempfile
import zipfile


def main():
    if not shutil.which('pwsh') and not os.environ.get('GITHUB_ACTIONS'):
        print('skip (PowerShell is unavailable)')
        return

    script = pathlib.Path(__file__).with_name('windows-package.ps1')
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp) / 'lib' / 'pony' / 'nightly'
        dest = pathlib.Path(tmp) / 'ponyc.zip'
        paths = ['bin/ponyc.exe', 'lib/ponyrt.lib', 'packages/builtin/array.pony',
                 'include/pony/pony.h', 'LICENSE', 'licenses/llvm.txt']
        for path in paths:
            file = root / path
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(path.encode())

        command = ['pwsh', '-NoProfile', '-File', str(script),
                   '-Root', str(root), '-DestinationPath', str(dest)]
        subprocess.run(command, check=True)
        with zipfile.ZipFile(dest) as archive:
            for path in paths:
                if archive.read(path) != path.encode():
                    raise SystemExit(f"wrong contents for {path}")

        (root / 'LICENSE').unlink()
        result = subprocess.run(command, capture_output=True)
        if result.returncode == 0 or b'LICENSE' not in result.stderr:
            raise SystemExit("packaging did not report the missing LICENSE")
    print("ok (Windows archive contents and missing license)")


if __name__ == '__main__':
    main()
