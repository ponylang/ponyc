#!/usr/bin/env python3
"""Exercise the libraries runner with a tiny llvm-project archive and checkout."""

import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import time
from unittest.mock import patch as patch_environment


LIB = Path(__file__).resolve().parents[1] / 'lib'


def run(root, *args, error=None):
    result = subprocess.run(args, cwd=root, text=True, capture_output=True, timeout=90)
    if error is None:
        if result.returncode:
            raise AssertionError(result.stdout + result.stderr)
    elif result.returncode == 0 or error not in result.stdout + result.stderr:
        raise AssertionError(f'expected {error!r}: {result.stdout}{result.stderr}')
    return result.stdout.strip()


def make_llvm(root, value):
    llvm = root / 'llvm'
    llvm.mkdir(parents=True)
    (llvm / 'include').mkdir()
    (llvm / 'CMakeLists.txt').write_text(
        'add_library(llvm-probe STATIC main.c)\ninstall(TARGETS llvm-probe DESTINATION lib)\n'
        'install(DIRECTORY include/ DESTINATION include)\n')
    (llvm / 'main.c').write_text(
        f'const char* llvm_probe(void) {{ return "{value}"; }}\n')


def archive(root, tree):
    path = root / 'source.tar.gz'
    with tarfile.open(path, 'w:gz') as tar:
        tar.add(tree, arcname='llvm-project')
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    (root / 'lib/llvm/source.json').write_text(json.dumps(
        {'url': path.as_uri(), 'sha256': digest, 'revision': 'fixture'}
    ))
    return path


def patch(value):
    return ('diff --git a/llvm/main.c b/llvm/main.c\n'
            '--- a/llvm/main.c\n+++ b/llvm/main.c\n@@ -1 +1 @@\n'
            '-const char* llvm_probe(void) { return "upstream"; }\n'
            f'+const char* llvm_probe(void) {{ return "{value}"; }}\n')


def main():
    with tempfile.TemporaryDirectory(prefix='llvm source ') as temporary:
        # On macOS, the temporary directory is behind a symlink. The build uses the real path.
        root = Path(temporary).resolve()
        lib = root / 'lib'
        patches = lib / 'llvm/patches'
        patches.mkdir(parents=True)
        for name in ('build-libs.cmake', 'CMakePresets.json', 'llvm/prepare.cmake'):
            shutil.copyfile(LIB / name, lib / name)
        (lib / 'CMakeLists.txt').write_text(
            'cmake_minimum_required(VERSION 3.25)\nproject(probe C)\n'
            'include(llvm/prepare.cmake)\nponyc_llvm_source(src)\n'
            'add_subdirectory("${src}/llvm" llvm-build)\n')
        upstream = root / 'upstream'
        make_llvm(upstream, 'upstream')
        local = root / 'checkout'
        make_llvm(local, 'local')
        source_archive = archive(root, upstream)
        entry = patches / 'probe.diff'
        entry.write_text(patch('patched'))
        driver = ('-P', 'lib/build-libs.cmake')

        client = root / 'client'
        client.mkdir()
        (client / 'CMakeLists.txt').write_text(
            'cmake_minimum_required(VERSION 3.25)\nproject(client C)\n'
            'add_executable(client main.c)\n'
            'target_link_libraries(client PRIVATE '
            '"${prefix}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}llvm-probe${CMAKE_STATIC_LIBRARY_SUFFIX}")\n')
        (client / 'main.c').write_text(
            '#include <stdio.h>\nconst char* llvm_probe(void);\n'
            'int main(void) { puts(llvm_probe()); }\n')

        def build(expected, *options):
            # Some versions of make compare timestamps in whole seconds. Changed sources
            # must be newer than the objects from the previous build.
            time.sleep(1 - time.time() % 1)
            run(root, 'cmake', *options, *driver)
            prefix = Path(os.environ.get('DESTDIR', '') + str(root / 'build/libs'))
            run(root, 'cmake', '-S', client, '-B', 'client-build', f'-Dprefix={prefix}')
            run(root, 'cmake', '--build', 'client-build')
            output = run(root, root / 'client-build/client')
            if output != expected:
                raise AssertionError(f'expected {expected!r}, linked client printed {output!r}')

        # Source archives have no enclosing .git. A checkout must apply the same patches.
        pin = lib / 'llvm/source.json'
        published = pin.read_text()
        pin.write_text(published.replace(source_archive.as_uri(), (root / 'unavailable').as_uri()))
        offline = '-DPONYC_LLVM_ARCHIVE=source.tar.gz'
        build('patched', offline)
        pin.write_text(published)
        run(root, 'git', 'init', '-q')
        entry.write_text(patch('revised'))
        build('revised')

        entry.unlink()
        build('upstream')
        entry.write_text(patch('restored'))
        (patches / 'z.diff').write_text('invalid patch\n')
        run(root, 'cmake', *driver, error='patch')
        (patches / 'z.diff').unlink()
        build('restored')

        override = f'-DPONYC_LLVM_SOURCE_DIR={local}'
        header = local / 'llvm/include/local.h'
        header.write_text('before')
        os.utime(header, (100, 100))
        build('local', override)
        installed_header = root / 'build/libs/include/local.h'
        header.write_text('second')
        installed_time = installed_header.stat().st_mtime_ns
        os.utime(header, ns=(installed_time, installed_time))
        build('local', override)
        if installed_header.read_text() != 'second':
            raise AssertionError('stale installed header after editing the same LLVM checkout')
        if os.name != 'nt':
            with patch_environment.dict(os.environ, {'DESTDIR': str(root / 'stage')}):
                build('local', override)
                build('restored', offline)
                staged_header = Path(str(root / 'stage') + str(installed_header))
                if staged_header.exists() or not installed_header.exists():
                    raise AssertionError('removing obsolete files crossed installation prefixes')
        build('restored', offline)
        if installed_header.exists():
            raise AssertionError('local-only header survived switching to the pinned archive')
        build('local', override)
        build('restored')
        run(root, 'cmake', override, offline, *driver, error='Set only one')
        source_archive.write_bytes(b'bad archive')
        run(root, 'cmake', offline, *driver, error='has SHA256')

        # Older archived source timestamps must not preserve objects from the previous pin.
        entry.unlink()
        older = root / 'older'
        make_llvm(older, 'older')
        os.utime(older / 'llvm/main.c', (1, 1))
        archive(root, older)
        build('older')
    print('LLVM archive, patch changes, retries, and local checkout transitions passed')


if __name__ == '__main__':
    main()
