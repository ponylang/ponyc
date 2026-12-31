#!/usr/bin/env python3
"""Classify a PR's changed files into the CI suites that must run.

The `changes` job in `pr.yml` uses this script to select suites. The script
reads one JSON object per line from stdin. Each object describes one changed
file with a `filename` and an optional `previous_filename`. A rename can affect
suites at both paths, but counts only once toward the API cap. The script
writes `<suite>=true|false` for each suite to stdout in `$GITHUB_OUTPUT` format.

The rules are the suites' original `paths:` blocks, transcribed as plain
prefix/suffix/exact tests -- no glob engine -- plus two deliberate departures
from those blocks. First, `test/rt-stress/` and `test/rt-systematic/` are
excluded from every suite -- with one exception: the `.pony` source of the
generative, tcp-swarm, udp-swarm, reask-activation and suspend-drain workloads
(`test/rt-stress/<workload>/**/*.pony`) triggers the `ponyc` suite so a compile
check catches syntax errors, type errors, and stdlib API drift at PR time. The
`ponyc` suite also runs the short reask-activation check. Other test workloads
run in scheduled workflows (`stress-test-*` and `ponyc-weekly-checks.yml`) or
by hand (suspend-drain). The stress harness's Python orchestration is linted by
`lint-python.yml` and tested by `test-rt-stress.yml` when it changes;
`test/rt-systematic/` carries no Python (its orchestrator lives under
`.ci-scripts/`). So a PR touching only the excluded subset needs none of these
suites.

Second, the shared CMake build system -- the top-level `CMakeLists.txt`,
`CMakePresets.json`, and `cmake/` -- triggers `pony_compiler`. That suite builds
`pony-compiler-tests`, a target that `add_pony_binary` (in
`cmake/PonyBinary.cmake`) defines and `cmake --build --preset debug --target
pony-compiler-tests` compiles, so a build-system change can break its build.
`ponyc` and `tools` already match these files through their broad rules; only
`pony_compiler`'s allowlist would otherwise skip them. Build-system doc and yaml
files stay excluded, so this stays in sync with the union filter (below) without
a re-include.

The rules must stay in sync with the union `paths:` filter at the top of
`pr.yml`: a file that triggers any suite here must also match the workflow-level
filter, or the workflow never starts and that suite silently never runs.
(`ssl_backends` is a subset of `ponyc`, and `ponyc` is a subset of `tools`, so
the union is exactly `tools` plus `pony_compiler`.)

Editing `pr.yml` itself re-triggers every suite: each suite's original filter
re-included its own workflow file, and now there is one shared file.

An empty list can indicate an API failure. At the API limit of 3000 files,
the list may be incomplete. In both cases the script selects every suite to
avoid skipping a required check.

Stdlib only; no pip install on any CI runner.
"""
import json
import sys

FILES_API_CAP = 3000
WORKFLOW_FILE = '.github/workflows/pr.yml'


def excluded(path):
    if path.endswith('.pony') and (
            path.startswith('test/rt-stress/generative/')
            or path.startswith('test/rt-stress/tcp-swarm/')
            or path.startswith('test/rt-stress/udp-swarm/')
            or path.startswith('test/rt-stress/reask-activation/')
            or path.startswith('test/rt-stress/suspend-drain/')):
        return False
    return (path.endswith('.md') or path.endswith('.yml')
            or path.startswith('.dockerfiles/')
            or path.startswith('.ci-dockerfiles/')
            or path.startswith('test/rt-stress/')
            or path.startswith('test/rt-systematic/')
            or path == '.gitignore' or path == '.markdownlintignore')


def matches_ponyc(path):
    return (not excluded(path) and not path.startswith('tools/')) \
        or path == WORKFLOW_FILE


def matches_build_system(path):
    return not excluded(path) and (
        path == 'CMakeLists.txt'
        or path == 'CMakePresets.json'
        or path.startswith('cmake/'))


def matches_pony_compiler(path):
    return (path.startswith('src/libponyc/')
            or path.startswith('tools/lib/ponylang/pony_compiler/')
            or matches_build_system(path)
            or path == WORKFLOW_FILE)


def matches_ssl_backends(path):
    return (not excluded(path)
            and (path.startswith('packages/net/')
                 or path.startswith('packages/crypto/'))) \
        or path == WORKFLOW_FILE


def matches_tools(path):
    return not excluded(path) or path == WORKFLOW_FILE


SUITES = (('ponyc', matches_ponyc),
          ('pony_compiler', matches_pony_compiler),
          ('tools', matches_tools),
          ('ssl_backends', matches_ssl_backends))


def classify(paths):
    return {name: any(m(p) for p in paths) for name, m in SUITES}


def render(result):
    return ''.join(f"{n}={'true' if result[n] else 'false'}\n"
                   for n, _ in SUITES)


def checked_path(path):
    if not isinstance(path, str) or not path:
        raise ValueError("expected a nonempty filename")
    return path


def main():
    paths = []
    file_count = 0
    for line in sys.stdin:
        if not line.strip():
            continue
        record = json.loads(line)
        paths.append(checked_path(record['filename']))
        previous = record.get('previous_filename')
        if previous is not None:
            paths.append(checked_path(previous))
        file_count += 1

    if not file_count:
        print("warning: no changed files on stdin; "
              "running all suites.", file=sys.stderr)
        result = {n: True for n, _ in SUITES}
    elif file_count >= FILES_API_CAP:
        print(f"warning: changed-file list hit the API cap ({FILES_API_CAP}); "
              "running all suites.", file=sys.stderr)
        result = {n: True for n, _ in SUITES}
    else:
        result = classify(paths)
    sys.stdout.write(render(result))


if __name__ == '__main__':
    main()
