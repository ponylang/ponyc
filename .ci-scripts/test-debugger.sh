#!/usr/bin/env bash
# Print the PONY_TEST_DEBUGGER command for a Unix CI leg. A workflow does:
#
#   export PONY_TEST_DEBUGGER="$(.ci-scripts/test-debugger.sh lldb)"
#   ctest --preset x86-64-debug -L ci-core
#
# The printed command invokes run_under_debugger.py, which runs each test binary
# directly and launches lldb or gdb only when the binary terminates from a
# signal. That avoids debugger startup overhead on passing tests while keeping
# full crash backtraces.
#
# cmake's test wrappers and full-program-runner split PONY_TEST_DEBUGGER on
# spaces with quote handling and append the test binary after `--`.
#
# The signal pass-through list (`PASS_THROUGH_SIGNALS` in
# .ci-scripts/run_under_debugger.py) applies during crash re-runs so the
# debugger does not stop on signals that the runtime or tests raise in normal
# operation. A test that raises a new signal must add it there.
#
# The Windows counterpart, test-debugger.ps1, forwards no signals: Windows
# raise() calls the handler directly instead of raising an OS signal that the
# debugger intercepts, so lldb does not stop on it.
set -euo pipefail

case "${1:-}" in
  lldb|gdb)
    debugger="$1"
    ;;
  *)
    echo "usage: ${0} {lldb|gdb}" >&2
    exit 1
    ;;
esac

if ! command -v python3 >/dev/null 2>&1; then
  echo "error: python3 is required for ${0}" >&2
  exit 1
fi

script_dir="$(CDPATH='' cd -- "$(dirname "$0")" && pwd)"
runner="${script_dir}/run_under_debugger.py"

# full-program-runner splits PONY_TEST_DEBUGGER on ASCII spaces and only
# handles double quotes around multi-word tokens, so quote only when needed.
if [[ "$runner" == *" "* ]]; then
  runner_arg="\"${runner}\""
else
  runner_arg="${runner}"
fi

echo "python3 ${runner_arg} --debugger ${debugger} --"
