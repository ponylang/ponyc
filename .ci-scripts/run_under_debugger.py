#!/usr/bin/env python3
"""Run a POSIX test binary directly and re-run under lldb or gdb on signal death.

When the child exits normally (WIFEXITED, including exit codes >= 128), no
debugger starts. When the child terminates from a catchable signal
(WIFSIGNALED, other than SIGKILL), this runner re-executes it under lldb or gdb
to stream a crash backtrace, scrubs `exited with status = ` from debugger output
so downstream wrappers cannot override a crash with a re-run's exit status, and
exits with 128 + signal.

POSIX-only (Windows uses .ci-scripts/test-debugger.ps1). Python 3.9+, stdlib
only.
"""

import errno
import os
import re
import selectors
import signal
import subprocess
import sys

PASS_THROUGH_SIGNALS = (
    "SIGINT",
    "SIGTERM",
    "SIGUSR2",
    "SIGPIPE",
    "SIGCHLD",
)

ENV_PREFIX = "process launch --environment "
STATUS_MARKER = b"exited with status = "
STATUS_SCRUBBED = b"exited with status: "
LLDB_NON_BREAKPOINT_STOP_RE = re.compile(rb"stop reason = (?!breakpoint\b)")
GDB_SIGNAL_RE = re.compile(rb"(?:^|\n)(?:Program|Thread [^\n]*) received signal ")
GDB_EXIT_RE = re.compile(rb"exited (?:normally|with code )")
KILL_GRACE_SECONDS = 2.0


class _Terminated(BaseException):
    def __init__(self, signum):
        super().__init__(signum)
        self.signum = signum


def _usage():
    sys.stderr.write(
        "usage: run_under_debugger.py --debugger {lldb|gdb} "
        "[--one-line CMD ...] -- <binary> [args...]\n"
    )


def parse_args(argv):
    """Parse CLI options before `--` and return `(debugger, one_lines, cmd)`."""
    debugger = None
    one_lines = []
    i = 0
    sep = None
    while i < len(argv):
        arg = argv[i]
        if arg == "--":
            sep = i
            break
        if arg == "--debugger":
            if i + 1 >= len(argv):
                raise ValueError("missing value for --debugger")
            debugger = argv[i + 1]
            i += 2
        elif arg.startswith("--debugger="):
            debugger = arg.split("=", 1)[1]
            i += 1
        elif arg == "--one-line":
            if i + 1 >= len(argv):
                raise ValueError("missing value for --one-line")
            one_lines.append(argv[i + 1])
            i += 2
        elif arg.startswith("--one-line="):
            one_lines.append(arg.split("=", 1)[1])
            i += 1
        else:
            raise ValueError(f"unknown option: {arg}")

    if debugger not in ("lldb", "gdb"):
        raise ValueError("debugger must be 'lldb' or 'gdb'")
    if sep is None:
        raise ValueError("missing '--' separator before command")
    cmd = argv[sep + 1 :]
    if not cmd:
        raise ValueError("missing test command after '--'")
    return debugger, one_lines, cmd


def extract_env_and_one_lines(one_lines):
    """Split macOS `process launch --environment KEY=VAL` lines from others."""
    env_pairs = []
    other_one_lines = []
    for line in one_lines:
        if line.startswith(ENV_PREFIX):
            rest = line[len(ENV_PREFIX) :]
            if "=" in rest:
                key, val = rest.split("=", 1)
                if key:
                    env_pairs.append((key, val))
                    continue
        other_one_lines.append(line)
    return env_pairs, other_one_lines


def _escape_lldb_double_quoted(text):
    return text.replace("\\", "\\\\").replace('"', '\\"').replace("`", "\\`")


def build_debugger_cmd(debugger, env_pairs, other_one_lines, cmd):
    """Build the batch `lldb` or `gdb` command line for a crash re-run."""
    if debugger == "lldb":
        args = ["lldb", "--batch"]
        for key, val in env_pairs:
            quoted = _escape_lldb_double_quoted(f"{key}={val}")
            args.extend(
                ["--one-line", f'settings append target.env-vars "{quoted}"']
            )
        for line in other_one_lines:
            args.extend(["--one-line", line])
        args.extend(
            [
                "--one-line",
                "breakpoint set --name main",
                "--one-line",
                "run",
            ]
        )
        for sig_name in PASS_THROUGH_SIGNALS:
            args.extend(
                [
                    "--one-line",
                    f"process handle {sig_name} --pass true --stop false",
                ]
            )
        args.extend(
            [
                "--one-line",
                "thread continue",
                "--one-line-on-crash",
                "frame variable",
                "--one-line-on-crash",
                "register read",
                "--one-line-on-crash",
                "bt all",
                "--one-line-on-crash",
                "quit 1",
                "--",
            ]
        )
        args.extend(cmd)
        return args

    if other_one_lines:
        raise ValueError(
            "--one-line (other than 'process launch --environment KEY=VAL') "
            "is only supported with --debugger lldb"
        )

    args = [
        "gdb",
        "--quiet",
        "--batch",
        "--return-child-result",
        "--eval-command=set confirm off",
        "--eval-command=set pagination off",
    ]
    for sig_name in PASS_THROUGH_SIGNALS:
        args.append(f"--eval-command=handle {sig_name} nostop pass")
    args.extend(
        [
            "--eval-command=run",
            "--eval-command=info args",
            "--eval-command=info locals",
            "--eval-command=info registers",
            "--eval-command=thread apply all bt full",
            "--eval-command=quit",
            "--args",
        ]
    )
    args.extend(cmd)
    return args


def scrub_debugger_output(data):
    """Neutralize `exited with status = ` markers matched by downstream wrappers.

    Matches both pony_lldb_exit_status in cmake/LldbExitStatus.cmake and the
    lldb status parser in test/full-program-runner/_tester.pony.
    """
    return data.replace(STATUS_MARKER, STATUS_SCRUBBED)


def crash_reproduced(debugger, combined):
    """Return True if debugger output shows a real stop rather than a clean exit."""
    if debugger == "lldb":
        return LLDB_NON_BREAKPOINT_STOP_RE.search(combined) is not None
    return (
        GDB_SIGNAL_RE.search(combined) is not None
        and GDB_EXIT_RE.search(combined) is None
        and b"Program terminated with signal " not in combined
    )


def _signal_name(sig):
    try:
        return signal.Signals(sig).name
    except ValueError:
        return None


def _format_signal(sig):
    name = _signal_name(sig)
    return f"signal {sig} ({name})" if name else f"signal {sig}"


def _crash_exit_code(sig):
    return 128 + sig if 0 < sig < 128 else 1


def _terminate_child(proc, signum, isolated_group):
    if proc is None:
        return
    if isolated_group:
        try:
            os.killpg(proc.pid, signum)
        except OSError:
            pass
        try:
            proc.wait(timeout=KILL_GRACE_SECONDS)
        except subprocess.TimeoutExpired:
            pass
        # Always SIGKILL the isolated group so SIGTERM-ignoring grandchildren
        # cannot survive if the direct child exited promptly.
        try:
            os.killpg(proc.pid, signal.SIGKILL)
        except OSError:
            pass
        proc.wait()
    else:
        # Caller owns our process group (for example CMake/CTest). Forward the
        # signal to the group while we ignore it, then SIGKILL the child if it
        # ignores the grace window.
        try:
            os.killpg(0, signum)
        except OSError:
            try:
                proc.send_signal(signum)
            except OSError:
                pass
        try:
            proc.wait(timeout=KILL_GRACE_SECONDS)
        except subprocess.TimeoutExpired:
            try:
                proc.kill()
            except OSError:
                pass
            proc.wait()
    for stream in (proc.stdout, proc.stderr):
        if stream is not None:
            try:
                stream.close()
            except OSError:
                pass


def _stream_debugger_output(proc):
    """Stream and scrub debugger stdout/stderr live; return raw combined bytes."""
    sel = selectors.DefaultSelector()
    targets = {
        proc.stdout: sys.stdout.buffer,
        proc.stderr: sys.stderr.buffer,
    }
    carries = {
        proc.stdout: b"",
        proc.stderr: b"",
    }
    raw_chunks = []
    tail_keep = len(STATUS_MARKER) - 1

    sel.register(proc.stdout, selectors.EVENT_READ)
    sel.register(proc.stderr, selectors.EVENT_READ)

    try:
        while sel.get_map():
            for key, _ in sel.select():
                stream = key.fileobj
                chunk = os.read(stream.fileno(), 4096)
                if not chunk:
                    if carries[stream]:
                        targets[stream].write(scrub_debugger_output(carries[stream]))
                        targets[stream].flush()
                        carries[stream] = b""
                    sel.unregister(stream)
                    stream.close()
                    continue
                raw_chunks.append(chunk)
                buf = scrub_debugger_output(carries[stream] + chunk)
                if len(buf) > tail_keep:
                    targets[stream].write(buf[:-tail_keep])
                    targets[stream].flush()
                    carries[stream] = buf[-tail_keep:]
                else:
                    carries[stream] = buf
    finally:
        for stream, target in targets.items():
            if carries[stream]:
                target.write(scrub_debugger_output(carries[stream]))
                target.flush()
                carries[stream] = b""
        sel.close()
        for stream in (proc.stdout, proc.stderr):
            if stream is not None and not stream.closed:
                try:
                    stream.close()
                except OSError:
                    pass

    proc.wait()
    return b"".join(raw_chunks)


def run(argv):
    """Execute the test command directly, re-running under a debugger on crash."""
    try:
        debugger, one_lines, cmd = parse_args(argv)
        env_pairs, other_one_lines = extract_env_and_one_lines(one_lines)
        dbg_cmd = build_debugger_cmd(debugger, env_pairs, other_one_lines, cmd)
    except ValueError as exc:
        sys.stderr.write(f"run_under_debugger.py: {exc}\n")
        _usage()
        return 2

    child_env = os.environ.copy()
    for key, val in env_pairs:
        child_env[key] = val

    # If the caller already made us a process-group leader (CMake/CTest), keep
    # children in our group so a process-group SIGKILL on timeout reaps them.
    # Otherwise isolate children into their own group so a single-PID SIGTERM
    # from full-program-runner tears down the whole child tree.
    isolate_group = os.getpgrp() != os.getpid()
    active = None

    def _on_signal(signum, _frame):
        raise _Terminated(signum)

    old_term = signal.signal(signal.SIGTERM, _on_signal)
    old_int = signal.signal(signal.SIGINT, _on_signal)

    try:
        try:
            active = subprocess.Popen(
                cmd, env=child_env, start_new_session=isolate_group
            )
        except OSError as exc:
            sys.stderr.write(
                f"[run_under_debugger] failed to execute {cmd[0]}: {exc}\n"
            )
            return 127 if exc.errno == errno.ENOENT else 126

        rc = active.wait()
        active = None

        if rc >= 0:
            return rc

        sig = -rc
        crash_rc = _crash_exit_code(sig)
        if sig == signal.SIGKILL:
            sys.stderr.write(
                f"[run_under_debugger] {cmd[0]} terminated by "
                f"{_format_signal(sig)}; skipping {debugger} re-run "
                f"(SIGKILL cannot be caught)\n"
            )
            sys.stderr.flush()
            return crash_rc

        sys.stderr.write(
            f"[run_under_debugger] {cmd[0]} terminated by "
            f"{_format_signal(sig)}; re-running under {debugger} for backtrace\n"
        )
        sys.stdout.flush()
        sys.stderr.flush()

        try:
            active = subprocess.Popen(
                dbg_cmd,
                env=child_env,
                stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                start_new_session=isolate_group,
            )
        except OSError as exc:
            sys.stderr.write(
                f"[run_under_debugger] failed to start {debugger}: {exc}\n"
            )
            return crash_rc

        combined = _stream_debugger_output(active)
        active = None

        if not crash_reproduced(debugger, combined):
            sys.stderr.write(
                f"[run_under_debugger] crash (signal {sig}) did not reproduce "
                f"under {debugger}; failing test\n"
            )
            sys.stderr.flush()

        return crash_rc
    except _Terminated as exc:
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        _terminate_child(active, exc.signum, isolate_group)
        return _crash_exit_code(exc.signum)
    finally:
        signal.signal(signal.SIGTERM, old_term)
        signal.signal(signal.SIGINT, old_int)


if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))
