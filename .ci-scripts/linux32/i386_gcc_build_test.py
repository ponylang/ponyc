#!/usr/bin/env python3
"""Self-contained tests for i386-gcc-build.bash and i386-gcc-container.sh.

Each case lays out the two scripts and i386-alpine.env in a temporary
checkout. A stub `docker` first on PATH records its arguments, then runs the
container script with `sh -eu` and only the variables `docker run -e` passes,
with stubs for the tools the container script calls (apk, uname, gcc, cmake,
git, python3). The stubs log their calls, so the tests check what each mode
builds or restores without Docker or a compiler.

Run: python3 .ci-scripts/linux32/i386_gcc_build_test.py
Exits 0 if every check passes, 1 otherwise.
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), 'libs-cache'))
from common import EXIT_ERROR  # noqa: E402
SCRIPTS = ('i386-gcc-build.bash', 'i386-gcc-container.sh', 'i386-alpine.env')
CONTAINER = '.ci-scripts/linux32/i386-gcc-container.sh'

FAILURES = []

# Records the docker arguments, then runs `sh -eu <script>` from the end of
# them with the -e variables, as `docker run` would.
# The shebang names this interpreter, not `env python3`: a stub python3 is
# first on PATH.
DOCKER_STUB = "#!" + sys.executable + """
import os, subprocess, sys
args = sys.argv[1:]
with open(os.environ['STUB_DIR'] + '/docker.args', 'w') as f:
    f.write('\\n'.join(args) + '\\n')
if os.environ.get('STUB_DOCKER_RC'):
    sys.exit(int(os.environ['STUB_DOCKER_RC']))
env = {k: os.environ[k] for k in ('PATH', 'STUB_DIR', 'STUB_UNAME',
       'STUB_TRIPLE', 'STUB_CMAKE_FAIL', 'STUB_MISS') if k in os.environ}
i = 0
while i < len(args):
    if args[i] == '-e':
        name, _, value = args[i + 1].partition('=')
        if _:
            env[name] = value
        elif name in os.environ:
            env[name] = os.environ[name]
        i += 2
    else:
        i += 1
sys.exit(subprocess.run(['sh', '-eu', args[-1]], env=env).returncode)
"""

TOOL_STUB = """#!/bin/sh
printf '%s\\n' "$*" >> "$STUB_DIR/{name}.log"
{body}
exit 0
"""

TOOL_BODIES = {
    'apk': '',
    'git': '',
    'uname': 'echo "${STUB_UNAME:-i686}"',
    'gcc': 'echo "${STUB_TRIPLE:-i586-alpine-linux-musl}"',
    'cmake': ('case "$*" in *"${STUB_CMAKE_FAIL:-no-such-args}"*) '
              'exit 2 ;; esac'),
    'python3': '[ -n "${STUB_MISS:-}" ] && touch .libs-cache-miss || true',
}


def check(label, got, want):
    if got != want:
        FAILURES.append(f"{label}: got {got!r}, want {want!r}")


class Result:
    def __init__(self, rc, out, stub_dir, checkout):
        self.rc = rc
        self.out = out
        self.stub_dir = stub_dir
        self.marker = os.path.exists(
            os.path.join(checkout, '.libs-cache-miss'))
        self.docker = self.log('docker.args')
        self.cmake = self.log('cmake.log')
        self.python3 = self.log('python3.log')
        self.git = self.log('git.log')

    def log(self, name):
        path = os.path.join(self.stub_dir, name)
        if not os.path.exists(path):
            return None
        with open(path) as f:
            return f.read().splitlines()


def run(args, env_file='copy', env_extra=None, marker=False):
    with tempfile.TemporaryDirectory() as tmp:
        checkout = os.path.join(tmp, 'checkout')
        scripts = os.path.join(checkout, '.ci-scripts', 'linux32')
        os.makedirs(scripts)
        for name in SCRIPTS:
            if name == 'i386-alpine.env' and env_file != 'copy':
                if env_file is not None:
                    with open(os.path.join(scripts, name), 'w') as f:
                        f.write(env_file)
                continue
            shutil.copy(os.path.join(HERE, name), scripts)
        if marker:
            open(os.path.join(checkout, '.libs-cache-miss'), 'w').close()
        bindir = os.path.join(tmp, 'bin')
        os.mkdir(bindir)
        for name, body in [('docker', None)] + list(TOOL_BODIES.items()):
            path = os.path.join(bindir, name)
            with open(path, 'w') as f:
                f.write(DOCKER_STUB if body is None
                        else TOOL_STUB.format(name=name, body=body))
            os.chmod(path, 0o755)
        stub_dir = os.path.join(tmp, 'logs')
        os.mkdir(stub_dir)
        env = {'PATH': bindir + os.pathsep + os.environ['PATH'],
               'STUB_DIR': stub_dir}
        env.update(env_extra or {})
        proc = subprocess.run(
            ['bash', '.ci-scripts/linux32/i386-gcc-build.bash', *args],
            cwd=checkout, env=env, capture_output=True, text=True)
        return Result(proc.returncode, proc.stdout, stub_dir, checkout)


RESTORE_ENV = {'LIBS_TAG': 't', 'GITHUB_TOKEN': 'x',
               'GITHUB_REPOSITORY': 'ponylang/ponyc'}


def without(var, value=None):
    env = dict(RESTORE_ENV)
    if value is None:
        del env[var]
    else:
        env[var] = value
    return env


def test_own_errors_exit_3_without_a_container():
    cases = [
        ("no mode", [], 'copy', None),
        ("two modes", ['runtime', 'full'], 'copy', None),
        ("unknown mode", ['bogus'], 'copy', None),
        ("no env file", ['runtime'], None, None),
        ("no ALPINE_BRANCH", ['runtime'], 'LIBS_PLATFORM=x\n', None),
        ("no LIBS_PLATFORM", ['runtime'], 'ALPINE_BRANCH=v3.24\n', None),
    ]
    for var in RESTORE_ENV:
        cases.append((f"restore without {var}", ['restore'], 'copy',
                      without(var)))
        cases.append((f"restore with empty {var}", ['restore'], 'copy',
                      without(var, '')))
    for label, args, env_file, env in cases:
        r = run(args, env_file=env_file, env_extra=env)
        check(f"{label}: exit", r.rc, EXIT_ERROR)
        check(f"{label}: starts no container", r.docker, None)


def test_container_invocation():
    r = run(['runtime'])
    check("runs an i386 container",
          r.docker[r.docker.index('--platform') + 1], 'linux/386')
    check("runs the checked-in container script under linux32",
          r.docker[-4:], ['linux32', 'sh', '-eu', CONTAINER])
    check("passes no script on stdin", '-i' in r.docker, False)
    check("runtime passes no token",
          any('GITHUB_TOKEN' in a for a in r.docker), False)


def test_image_and_label_follow_env_file():
    env_file = 'ALPINE_BRANCH=v3.99\nLIBS_PLATFORM=label\n'
    r = run(['restore'], env_file=env_file, env_extra=RESTORE_ENV)
    check("image from ALPINE_BRANCH", r.docker[-5], 'i386/alpine:3.99')
    check("restore uses LIBS_PLATFORM", '--platform label' in r.python3[0],
          True)


def test_runtime_builds_libponyrt_in_both_configs():
    r = run(['runtime'])
    check("runtime exit", r.rc, 0)
    configures = [c for c in r.cmake if c.startswith('-B ')]
    builds = [c for c in r.cmake if c.startswith('--build ')]
    check("configures debug then release",
          ['debug' if 'CMAKE_BUILD_TYPE=debug' in c else 'release'
           for c in configures], ['debug', 'release'])
    check("configures the runtime only",
          all('-DPONY_CROSS_LIBPONYRT=ON' in c and
              '-DCMAKE_C_COMPILER=gcc' in c for c in configures), True)
    check("builds only libponyrt",
          [('--target libponyrt' in c) for c in builds], [True, True])
    check("runtime doesn't touch the libs cache", r.python3, None)


def test_restore_hit_and_miss():
    r = run(['restore'], env_extra=RESTORE_ENV)
    check("restore hit exit", r.rc, 0)
    check("restore asks main then branch cache, never builds", r.python3,
          ['.ci-scripts/libs-cache/resolve_libs_cache.py --require-cache-hit '
           '--skip-on-miss --branch-cache --platform alpine3.24 --tag t'])
    check("restore builds nothing", r.cmake, None)
    check("restore hit leaves no marker", r.marker, False)
    check("restore forwards the token",
          '-e' in r.docker and 'GITHUB_TOKEN' in r.docker, True)
    check("restore doesn't forward GITHUB_WORKSPACE",
          any('GITHUB_WORKSPACE' in a for a in r.docker), False)

    r = run(['restore'], env_extra=dict(RESTORE_ENV, STUB_MISS='1'))
    check("restore miss exit", r.rc, 0)
    check("restore miss writes the marker", r.marker, True)
    check("restore miss prints a notice", '::notice::' in r.out, True)

    r = run(['restore'], env_extra=RESTORE_ENV, marker=True)
    check("restore hit removes a stale marker", r.marker, False)


def test_full_builds_both_configs():
    r = run(['full'])
    check("full exit", r.rc, 0)
    check("full builds debug then release with gcc", r.cmake, [
        '--preset debug -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++',
        '--build --preset debug -j 4',
        '--preset release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++',
        '--build --preset release -j 4'])
    check("full marks the checkout safe for git",
          bool(r.git) and 'safe.directory' in r.git[0], True)
    check("full doesn't touch the libs cache", r.python3, None)


def test_a_failed_config_doesnt_hide_the_other():
    for mode, failing in (('full', '--build --preset debug'),
                          ('runtime', 'CMAKE_BUILD_TYPE=debug')):
        r = run([mode], env_extra={'STUB_CMAKE_FAIL': failing})
        check(f"{mode} with a failing debug build: exit", r.rc != 0, True)
        check(f"{mode} with a failing debug build: release still runs",
              any('release' in c for c in r.cmake), True)
        check(f"{mode} with a failing debug build: error annotation",
              '::error::' in r.out, True)


def test_wrong_architecture_builds_nothing():
    for label, extra in (("uname x86_64", {'STUB_UNAME': 'x86_64'}),
                         ("gcc for x86_64",
                          {'STUB_TRIPLE': 'x86_64-alpine-linux-musl'})):
        r = run(['runtime'], env_extra=extra)
        check(f"{label}: exit", r.rc, 1)
        check(f"{label}: builds nothing", r.cmake, None)


def test_docker_exit_code_passes_through():
    check("docker failure", run(['runtime'],
          env_extra={'STUB_DOCKER_RC': '2'}).rc, 2)


def test_container_script_rejects_unknown_mode():
    proc = subprocess.run(['sh', '-eu', os.path.join(HERE,
                           'i386-gcc-container.sh')],
                          env={'PATH': os.environ['PATH'], 'MODE': 'bogus'},
                          capture_output=True)
    check("container script, unknown MODE", proc.returncode, EXIT_ERROR)


TESTS = [test_own_errors_exit_3_without_a_container,
         test_container_invocation,
         test_image_and_label_follow_env_file,
         test_runtime_builds_libponyrt_in_both_configs,
         test_restore_hit_and_miss,
         test_full_builds_both_configs,
         test_a_failed_config_doesnt_hide_the_other,
         test_wrong_architecture_builds_nothing,
         test_docker_exit_code_passes_through,
         test_container_script_rejects_unknown_mode]


def main():
    for t in TESTS:
        t()
    if FAILURES:
        print(f"FAIL ({len(FAILURES)}):")
        for f in FAILURES:
            print(f"  {f}")
        sys.exit(1)
    print(f"ok ({len(TESTS)} test functions)")


if __name__ == '__main__':
    main()
