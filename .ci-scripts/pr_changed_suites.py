#!/usr/bin/env python3
"""Classify a PR's changed files into the CI suites that must run.

The merged `pr.yml` workflow runs four suites -- `ponyc`, `pony_compiler`,
`tools`, and `ssl_backends` -- but most PRs touch only some of them. This is the
home-grown paths-filter the `changes` job uses to decide which suites to start:
it reads the PR's changed paths on stdin (one per line) and writes
`<suite>=true|false` for each suite to stdout in `$GITHUB_OUTPUT`
(`name=value`) format. `pony_compiler` has no job of its own: it turns on one
step of the `tools` job, so it must be a subset of `tools`.

The rules are the suites' original `paths:` blocks, transcribed as plain
prefix/suffix/exact tests -- no glob engine -- plus three deliberate departures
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
`pony_compiler`'s allowlist would otherwise skip them.

Third, `pony_compiler` skips the files that `excluded()` matches, which its
original block didn't. Without that, it wouldn't be a subset of `tools`.

The rules must stay in sync with the union `paths:` filter at the top of
`pr.yml`: a file that triggers any suite here must also match the workflow-level
filter, or the workflow never starts and that suite silently never runs.
(`ssl_backends` is a subset of `ponyc`, and `ponyc` and `pony_compiler` are
subsets of `tools`, so the union is exactly `tools`.)

Editing `pr.yml` itself re-triggers every suite: each suite's original filter
re-included its own workflow file, and now there is one shared file.

An empty listing and a truncated listing both run every suite. An empty listing
means the API failed (an outage, a transient error), not that nothing changed. A
truncated listing (3000 files, the API cap) means changed files were dropped. In
both cases, skipping suites risks a false green.

Stdlib only; no pip install on any CI runner.
"""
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
    return (path == 'CMakeLists.txt'
            or path == 'CMakePresets.json'
            or path.startswith('cmake/'))


def matches_pony_compiler(path):
    return (not excluded(path)
            and (path.startswith('src/libponyc/')
                 or path.startswith('tools/lib/ponylang/pony_compiler/')
                 or matches_build_system(path))) \
        or path == WORKFLOW_FILE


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


def main():
    paths = [line.strip() for line in sys.stdin if line.strip()]
    if not paths:                                    # empty listing -> run all
        print("warning: no changed files on stdin; "
              "running all suites.", file=sys.stderr)
        result = {n: True for n, _ in SUITES}
    elif len(paths) >= FILES_API_CAP:                # truncated listing -> run all
        print(f"warning: changed-file list hit the API cap ({FILES_API_CAP}); "
              "running all suites.", file=sys.stderr)
        result = {n: True for n, _ in SUITES}
    else:
        result = classify(paths)
    sys.stdout.write(render(result))


if __name__ == '__main__':
    main()
