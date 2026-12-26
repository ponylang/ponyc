#!/usr/bin/env python3
"""Self-contained test that the ponyc jobs in pr.yml run every ci-core test.

Run: python3 .ci-scripts/pr_test_jobs_test.py
Exits 0 if every check passes, 1 otherwise.

The matrix of `ponyc-x86_64-linux-glibc` divides the ci-core tests with ctest
name filters. One row has an `-E` filter and runs every other test, so a test
that this filter names runs only if another row's `-R` filter names it. A test
that has `shard` rows runs in full only if those rows are all of its parts.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PR_WORKFLOW = os.path.join(os.path.dirname(HERE), '.github', 'workflows', 'pr.yml')
JOB = 'ponyc-x86_64-linux-glibc'

SELECT = re.compile(r'^\s*select: (-[ER]) \^\(?([\w|-]+)\)?\$$')

FAILURES = []


def check(label, got, want):
    if got != want:
        FAILURES.append(f"{label}: got {got!r}, want {want!r}")


def matrix_rows(text):
    """The rows of JOB's matrix, each as (option, names, shard or None)."""
    job = re.search(rf'^  {re.escape(JOB)}:\n(.*?)(?=^  \S|\Z)', text, re.M | re.S)
    if job is None:
        return []
    include = re.search(r'^        include:\n((?: {10}.*\n)+)', job.group(1), re.M)
    if include is None:
        return []
    rows = []
    for row in re.split(r'^ {10}- ', include.group(1), flags=re.M)[1:]:
        select = shard = None
        for line in row.splitlines():
            if line.strip().startswith('select:'):
                select = SELECT.match(line)
            elif line.strip().startswith('shard:'):
                shard = line.split(':', 1)[1].strip()
        if select is None:
            rows.append((None, [], shard))
        else:
            rows.append((select.group(1), select.group(2).split('|'), shard))
    return rows


def problems(rows):
    """What keeps `rows` from running each test in full exactly once."""
    if not rows:
        return ['found no matrix rows']
    if any(option is None for option, _, _ in rows):
        return ['a row has no `select` that this test can read']
    rest = [names for option, names, _ in rows if option == '-E']
    if len(rest) != 1:
        return [f'{len(rest)} rows have an -E filter, not one']

    found = []
    shards = {}
    for option, names, shard in rows:
        if option == '-R':
            for name in names:
                shards.setdefault(name, []).append(shard)
        elif shard is not None:
            found.append('the -E row has a shard')
    for name in sorted(set(rest[0]) - set(shards)):
        found.append(f'no row runs {name}')
    for name in sorted(set(shards) - set(rest[0])):
        found.append(f'the -E row also runs {name}')
    for name, parts in sorted(shards.items()):
        whole = [f'{part}/{len(parts)}' for part in range(1, len(parts) + 1)]
        if parts != [None] and sorted(map(str, parts)) != sorted(whole):
            found.append(f'the rows for {name} are the parts {parts}')
    return found


def test_problems():
    rest = ('-E', ['a', 'b'], None)
    b = ('-R', ['b'], None)
    halves = [('-R', ['a'], '1/2'), ('-R', ['a'], '2/2')]
    check('a complete matrix', problems([rest, b] + halves), [])
    check('no rows', problems([]), ['found no matrix rows'])
    check('a row without a filter', problems([rest, b, (None, [], None)]),
          ['a row has no `select` that this test can read'])
    check('no -E row', problems([b]), ['0 rows have an -E filter, not one'])
    check('a test in no row', problems([rest] + halves), ['no row runs b'])
    check('a test in two rows', problems([rest, b, ('-R', ['c'], None)] + halves),
          ['the -E row also runs c'])
    check('a missing part', problems([rest, b, halves[0]]),
          ["the rows for a are the parts ['1/2']"])
    check('a part of another division',
          problems([rest, b, halves[0], ('-R', ['a'], '2/3')]),
          ["the rows for a are the parts ['1/2', '2/3']"])
    check('a repeated test', problems([rest, b, b] + halves),
          ['the rows for b are the parts [None, None]'])
    check('a shard of the rest',
          problems([('-E', ['a', 'b'], '1/2'), b] + halves),
          ['the -E row has a shard'])


def test_pr_workflow():
    with open(PR_WORKFLOW) as f:
        rows = matrix_rows(f.read())
    check('the matrix in pr.yml', problems(rows), [])


def main():
    test_problems()
    test_pr_workflow()
    if FAILURES:
        print('\n'.join(FAILURES), file=sys.stderr)
        print(f'{len(FAILURES)} check(s) failed', file=sys.stderr)
        return 1
    print('all PR test job checks passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())
