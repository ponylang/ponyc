#!/usr/bin/env python3
"""Self-contained test of the Zulip alert conditions in the workflows.

Run: python3 .ci-scripts/workflow_alerts_test.py
Exits 0 if every check passes, 1 otherwise.

A job that hits its time limit ends cancelled, not failed, so an alert step
guarded only by `failure()` stays silent when a job times out. Every Zulip alert
step whose condition uses `failure()` must therefore also use `cancelled()`.
The workflows in SHORT_JOBS are exempt: their jobs take a few minutes, far below
the time limit.
"""
import glob
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
WORKFLOWS = os.path.join(REPO, '.github', 'workflows')

ALERT_ACTION = 'zulip/github-actions-zulip/send-message@'
SHORT_JOBS = {
    'build-examples.yml',
    'build-nightly-image.yml',
    'changelog-bot.yml',
    'cloudsmith-package-sychronised.yml',
    'release-notes.yml',
    'verify-nightly-image-freshness.yml',
}

STEP_START = re.compile(r'^(\s*)- ')

FAILURES = []


def check(label, got, want):
    if got != want:
        FAILURES.append(f"{label}: got {got!r}, want {want!r}")


def alert_conditions(lines):
    """Yield (line number, condition text) for each alert step."""
    for number, line in enumerate(lines):
        if ALERT_ACTION not in line:
            continue
        start = number
        while not STEP_START.match(lines[start]):
            start -= 1
        indent = len(STEP_START.match(lines[start]).group(1))
        end = start + 1
        while end < len(lines):
            m = re.match(r'^(\s*)\S', lines[end])
            if m and len(m.group(1)) <= indent:
                break
            end += 1
        step = lines[start:end]
        condition = ''
        for k, text in enumerate(step):
            m = re.match(r'^\s*(?:- )?if:\s*(.*)$', text)
            if m:
                condition = m.group(1)
                if_indent = len(text) - len(text.lstrip())
                for more in step[k + 1:]:
                    more_indent = len(more) - len(more.lstrip())
                    if more.strip() and more_indent > if_indent:
                        condition += ' ' + more.strip()
                    else:
                        break
        yield number + 1, condition


def workflows():
    for path in sorted(glob.glob(os.path.join(WORKFLOWS, '*.yml'))):
        with open(path) as f:
            yield os.path.basename(path), f.read().splitlines()


def test_failure_alerts_also_fire_on_cancel():
    for name, lines in workflows():
        if name in SHORT_JOBS:
            continue
        silent = [number for number, condition in alert_conditions(lines)
                  if 'failure()' in condition
                  and 'cancelled()' not in condition]
        check(f"{name}, alert steps with failure() but not cancelled()",
              silent, [])


def test_short_jobs_exemptions_exist():
    names = {name for name, _ in workflows()}
    check("SHORT_JOBS entries without a workflow file",
          sorted(SHORT_JOBS - names), [])


def test_finds_alert_steps():
    # Guards the scan itself: if the action reference or the step parsing
    # breaks, the first test would pass without checking anything.
    found = sum(1 for _, lines in workflows()
                for _ in alert_conditions(lines))
    check("alert steps found (at least one)", found > 0, True)


def test_reads_folded_and_inline_conditions():
    lines = [
        "      - name: Send alert",
        "        if: >-",
        "          failure() ||",
        "          cancelled()",
        "        uses: " + ALERT_ACTION + "abc",
        "      - name: Next",
        "        if: ${{ failure() }}",
        "        uses: " + ALERT_ACTION + "abc",
    ]
    check("conditions parsed",
          [c for _, c in alert_conditions(lines)],
          [">- failure() || cancelled()", "${{ failure() }}"])


TESTS = [test_failure_alerts_also_fire_on_cancel,
         test_short_jobs_exemptions_exist,
         test_finds_alert_steps,
         test_reads_folded_and_inline_conditions]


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
