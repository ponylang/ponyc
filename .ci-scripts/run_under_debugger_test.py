#!/usr/bin/env python3
"""Standalone tests for run_under_debugger.py and test-debugger.sh."""

import json
import os
import pathlib
import re
import shlex
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time

import run_under_debugger as rud

SCRIPT_DIR = pathlib.Path(__file__).resolve().parent
RUNNER = SCRIPT_DIR / "run_under_debugger.py"
TEST_DEBUGGER_SH = SCRIPT_DIR / "test-debugger.sh"

EXPECTED_PASS_THROUGH = (
    "SIGINT",
    "SIGTERM",
    "SIGUSR2",
    "SIGPIPE",
    "SIGCHLD",
)

# Matches pony_lldb_exit_status in cmake/LldbExitStatus.cmake.
CMAKE_LLDB_STATUS_RE = re.compile(
    rb"Process [0-9]+ exited with status = -?[0-9]+"
)


def _write_exe(path, content):
    path.write_text(content, encoding="utf-8")
    path.chmod(path.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)


def _make_fake_debugger(bin_dir, name, log_path, script_body):
    path = bin_dir / name
    _write_exe(
        path,
        f"#!{sys.executable}\n"
        "import json, os, sys\n"
        f"with open({str(log_path)!r}, 'w', encoding='utf-8') as fh:\n"
        "    json.dump({'argv': sys.argv[1:], 'env': dict(os.environ)}, fh)\n"
        f"{script_body}\n",
    )
    return path


def _env_with_path(bin_dir):
    env = os.environ.copy()
    env["PATH"] = str(bin_dir) + os.pathsep + env.get("PATH", "")
    return env


def _run_wrapper(args, env=None):
    return subprocess.run(
        [sys.executable, str(RUNNER)] + list(args),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )


def _wait_pid_file(path, timeout=5.0):
    deadline = time.monotonic() + timeout
    while not path.exists() and time.monotonic() < deadline:
        time.sleep(0.02)
    assert path.exists(), f"pid file not created in time: {path}"
    return [int(tok) for tok in path.read_text(encoding="utf-8").split()]


def _assert_pids_dead(pids):
    for pid in pids:
        alive = True
        for _ in range(50):
            try:
                os.kill(pid, 0)
                time.sleep(0.02)
            except ProcessLookupError:
                alive = False
                break
        assert not alive, f"orphan process still alive: {pid}"


def test_parse_args_and_helpers():
    dbg, one_lines, cmd = rud.parse_args(
        ["--debugger", "lldb", "--", "/bin/true", "--flag"]
    )
    assert dbg == "lldb"
    assert one_lines == []
    assert cmd == ["/bin/true", "--flag"]

    dbg, one_lines, cmd = rud.parse_args(
        [
            "--debugger=gdb",
            "--one-line",
            "process launch --environment FOO=bar",
            "--one-line=settings show",
            "--",
            "/bin/echo",
            "--debugger",
            "ignored",
        ]
    )
    assert dbg == "gdb"
    assert one_lines == [
        "process launch --environment FOO=bar",
        "settings show",
    ]
    assert cmd == ["/bin/echo", "--debugger", "ignored"]

    env_pairs, other = rud.extract_env_and_one_lines(
        [
            "process launch --environment A=1",
            "process launch --environment =empty_key",
            "process launch --environment NOEQUALS",
            "settings show",
        ]
    )
    assert env_pairs == [("A", "1")]
    assert other == [
        "process launch --environment =empty_key",
        "process launch --environment NOEQUALS",
        "settings show",
    ]

    assert rud._crash_exit_code(signal.SIGSEGV) == 128 + signal.SIGSEGV
    assert rud._crash_exit_code(0) == 1
    assert rud._crash_exit_code(-1) == 1
    assert rud._crash_exit_code(128) == 1
    assert rud._signal_name(signal.SIGABRT) == "SIGABRT"
    assert rud._signal_name(99999) is None
    assert rud._format_signal(signal.SIGABRT) == f"signal {signal.SIGABRT} (SIGABRT)"
    assert rud._format_signal(99999) == "signal 99999"

    for bad in (
        [],
        ["--debugger"],
        ["--one-line"],
        ["--debugger", "cdb", "--", "/bin/true"],
        ["--debugger", "lldb"],
        ["--debugger", "lldb", "--"],
        ["--bogus", "--debugger", "lldb", "--", "/bin/true"],
        ["--debugger", "gdb", "--one-line", "settings show", "--", "/bin/true"],
    ):
        proc = _run_wrapper(bad)
        assert proc.returncode == 2, (bad, proc.returncode)
        assert b"usage:" in proc.stderr


def test_passing_and_normal_nonzero_skip_debugger():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        log = tmp_path / "dbg.json"
        _make_fake_debugger(tmp_path, "lldb", log, "sys.exit(99)")
        env = _env_with_path(tmp_path)

        for code in (0, 1, 42, 139, 162, 246, 255):
            proc = _run_wrapper(
                [
                    "--debugger",
                    "lldb",
                    "--",
                    sys.executable,
                    "-c",
                    f"import sys; print('ok-{code}'); sys.exit({code})",
                ],
                env=env,
            )
            assert proc.returncode == code, (code, proc.returncode, proc.stderr)
            assert f"ok-{code}".encode("ascii") in proc.stdout
            assert not log.exists(), f"debugger ran on normal exit {code}"


def test_direct_spawn_oserror():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        missing = tmp_path / "does-not-exist"
        proc = _run_wrapper(["--debugger", "lldb", "--", str(missing)])
        assert proc.returncode == 127
        assert b"failed to execute" in proc.stderr
        assert b"Traceback" not in proc.stderr

        noexec = tmp_path / "not-executable"
        noexec.write_text("hi\n", encoding="utf-8")
        noexec.chmod(0o644)
        proc = _run_wrapper(["--debugger", "lldb", "--", str(noexec)])
        assert proc.returncode == 126
        assert b"failed to execute" in proc.stderr
        assert b"Traceback" not in proc.stderr


def test_sigkill_skips_debugger_rerun():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        log = tmp_path / "lldb.json"
        _make_fake_debugger(tmp_path, "lldb", log, "sys.exit(99)")
        proc = _run_wrapper(
            [
                "--debugger",
                "lldb",
                "--",
                sys.executable,
                "-c",
                "import os, signal; os.kill(os.getpid(), signal.SIGKILL)",
            ],
            env=_env_with_path(tmp_path),
        )
        assert proc.returncode == 128 + signal.SIGKILL
        assert not log.exists(), "debugger must not run on SIGKILL"
        assert b"SIGKILL cannot be caught" in proc.stderr


def test_signal_crash_invokes_lldb_and_gdb_with_exact_flags():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        crash_cmd = [
            sys.executable,
            "-c",
            "import os, signal; os.kill(os.getpid(), signal.SIGABRT)",
        ]

        lldb_log = tmp_path / "lldb.json"
        _make_fake_debugger(
            tmp_path,
            "lldb",
            lldb_log,
            "print('* thread #1, stop reason = signal SIGABRT')\n"
            "print('frame #0: boom')\n"
            "sys.exit(1)",
        )
        proc = _run_wrapper(
            ["--debugger", "lldb", "--one-line", "settings show", "--"] + crash_cmd,
            env=_env_with_path(tmp_path),
        )
        assert proc.returncode == 128 + signal.SIGABRT
        assert b"terminated by signal" in proc.stderr
        assert b"frame #0: boom" in proc.stdout
        assert b"did not reproduce" not in proc.stderr
        recorded = json.loads(lldb_log.read_text(encoding="utf-8"))["argv"]
        custom_idx = recorded.index("settings show")
        bp_idx = recorded.index("breakpoint set --name main")
        run_idx = recorded.index("run")
        cont_idx = recorded.index("thread continue")
        assert custom_idx < bp_idx < run_idx < cont_idx
        for sig_name in EXPECTED_PASS_THROUGH:
            h_idx = recorded.index(f"process handle {sig_name} --pass true --stop false")
            assert run_idx < h_idx < cont_idx
        for crash_flag in ("frame variable", "register read", "bt all", "quit 1"):
            assert crash_flag in recorded
        assert recorded[-len(crash_cmd) - 1 :] == ["--"] + crash_cmd

        gdb_log = tmp_path / "gdb.json"
        _make_fake_debugger(
            tmp_path,
            "gdb",
            gdb_log,
            "print('Program received signal SIGABRT, Aborted.')\n"
            "print('#0  0x0 in abort ()')\n"
            "sys.exit(255)",
        )
        proc = _run_wrapper(
            ["--debugger", "gdb", "--"] + crash_cmd, env=_env_with_path(tmp_path)
        )
        assert proc.returncode == 128 + signal.SIGABRT
        assert b"#0  0x0 in abort ()" in proc.stdout
        assert b"did not reproduce" not in proc.stderr
        recorded = json.loads(gdb_log.read_text(encoding="utf-8"))["argv"]
        gdb_run_idx = recorded.index("--eval-command=run")
        for sig_name in EXPECTED_PASS_THROUGH:
            h_idx = recorded.index(f"--eval-command=handle {sig_name} nostop pass")
            assert h_idx < gdb_run_idx
        for flag in (
            "--eval-command=info args",
            "--eval-command=info locals",
            "--eval-command=info registers",
            "--eval-command=thread apply all bt full",
            "--eval-command=quit",
        ):
            assert recorded.index(flag) > gdb_run_idx
        assert recorded[-len(crash_cmd) - 1 :] == ["--args"] + crash_cmd


def test_intermittent_crash_scrubs_exit_status_and_fails():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        crash_cmd = [
            sys.executable,
            "-c",
            "import os, signal; os.kill(os.getpid(), signal.SIGABRT)",
        ]

        for status_num, hex_num in ((0, "0x00000000"), (42, "0x0000002a")):
            log = tmp_path / f"lldb_{status_num}.json"
            _make_fake_debugger(
                tmp_path,
                "lldb",
                log,
                "print('* thread #1, stop reason = breakpoint 1.1')\n"
                f"print('Process 7 exited with status = {status_num} ({hex_num})')\n"
                "sys.exit(0)",
            )
            proc = _run_wrapper(
                ["--debugger", "lldb", "--"] + crash_cmd,
                env=_env_with_path(tmp_path),
            )
            assert proc.returncode == 128 + signal.SIGABRT
            combined = proc.stdout + proc.stderr
            assert b"exited with status = " not in combined
            assert CMAKE_LLDB_STATUS_RE.search(combined) is None
            assert b"exited with status: " in proc.stdout
            assert b"did not reproduce" in proc.stderr

        # Marker on stderr AND split across separate writes/chunks.
        log_err = tmp_path / "lldb_stderr.json"
        _make_fake_debugger(
            tmp_path,
            "lldb",
            log_err,
            "import time\n"
            "sys.stderr.write('Process 7 exited with ')\n"
            "sys.stderr.flush()\n"
            "time.sleep(0.05)\n"
            "sys.stderr.write('status = 0 (0x00000000)\\n')\n"
            "sys.stderr.flush()\n"
            "sys.exit(0)",
        )
        proc = _run_wrapper(
            ["--debugger", "lldb", "--"] + crash_cmd,
            env=_env_with_path(tmp_path),
        )
        assert proc.returncode == 128 + signal.SIGABRT
        assert b"exited with status = " not in proc.stderr
        assert CMAKE_LLDB_STATUS_RE.search(proc.stdout + proc.stderr) is None
        assert b"exited with status: " in proc.stderr
        assert b"did not reproduce" in proc.stderr

        sigint_cmd = [
            sys.executable,
            "-c",
            "import os, signal; os.kill(os.getpid(), signal.SIGINT)",
        ]
        log = tmp_path / "lldb_sigint.json"
        _make_fake_debugger(
            tmp_path,
            "lldb",
            log,
            "print('* thread #1, stop reason = breakpoint 1.1')\n"
            "print('Process 7 exited with status = 2 (0x00000002)')\n"
            "sys.exit(0)",
        )
        proc = _run_wrapper(
            ["--debugger", "lldb", "--"] + sigint_cmd, env=_env_with_path(tmp_path)
        )
        assert proc.returncode == 128 + signal.SIGINT
        assert b"exited with status = " not in (proc.stdout + proc.stderr)
        assert b"did not reproduce" in proc.stderr


def test_gdb_reproduction_and_non_reproduction():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        crash_cmd = [
            sys.executable,
            "-c",
            "import os, signal; os.kill(os.getpid(), signal.SIGABRT)",
        ]

        # Multi-threaded GDB prints `Thread N "..." received signal ...`.
        log_mt = tmp_path / "gdb_mt.json"
        _make_fake_debugger(
            tmp_path,
            "gdb",
            log_mt,
            'print(\'Thread 2 "worker" received signal SIGABRT, Aborted.\')\n'
            "print('#0  0x0 in abort ()')\n"
            "sys.exit(255)",
        )
        proc = _run_wrapper(
            ["--debugger", "gdb", "--"] + crash_cmd, env=_env_with_path(tmp_path)
        )
        assert proc.returncode == 128 + signal.SIGABRT
        assert b"did not reproduce" not in proc.stderr

        for name, body in (
            (
                "exited_normally",
                "print('Program received signal SIGINT, Interrupt.')\n"
                "print('[Inferior 1 (process 9) exited normally]')\n"
                "sys.exit(0)",
            ),
            (
                "exited_code",
                "print('Program received signal SIGINT, Interrupt.')\n"
                "print('[Inferior 1 (process 9) exited with code 052]')\n"
                "sys.exit(42)",
            ),
            (
                "terminated_signal",
                "print('Program received signal SIGINT, Interrupt.')\n"
                "print('Program terminated with signal SIGINT, Interrupt.')\n"
                "sys.exit(255)",
            ),
        ):
            log = tmp_path / f"gdb_{name}.json"
            _make_fake_debugger(tmp_path, "gdb", log, body)
            proc = _run_wrapper(
                ["--debugger", "gdb", "--"] + crash_cmd, env=_env_with_path(tmp_path)
            )
            assert proc.returncode == 128 + signal.SIGABRT, name
            assert b"did not reproduce" in proc.stderr, name


def test_non_utf8_debugger_output():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        log = tmp_path / "lldb_bin.json"
        _make_fake_debugger(
            tmp_path,
            "lldb",
            log,
            "sys.stdout.buffer.write(b'raw=\\xff\\xfe stop reason = signal SIGABRT\\n')\n"
            "sys.stderr.buffer.write(b'err=\\x80\\x81\\n')\n"
            "sys.exit(1)",
        )
        crash_cmd = [
            sys.executable,
            "-c",
            "import os, signal; os.kill(os.getpid(), signal.SIGABRT)",
        ]
        proc = _run_wrapper(
            ["--debugger", "lldb", "--"] + crash_cmd, env=_env_with_path(tmp_path)
        )
        assert proc.returncode == 128 + signal.SIGABRT
        assert b"\xff\xfe" in proc.stdout
        assert b"\x80\x81" in proc.stderr


def test_missing_debugger_on_crash():
    with tempfile.TemporaryDirectory() as tmp:
        env = os.environ.copy()
        env["PATH"] = tmp
        crash_cmd = [
            sys.executable,
            "-c",
            "import os, signal; os.kill(os.getpid(), signal.SIGABRT)",
        ]
        proc = _run_wrapper(["--debugger", "lldb", "--"] + crash_cmd, env=env)
        assert proc.returncode == 128 + signal.SIGABRT
        assert b"failed to start lldb" in proc.stderr


def test_signal_teardown_and_streaming_preservation():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        dbg_log = tmp_path / "lldb.json"
        _make_fake_debugger(tmp_path, "lldb", dbg_log, "sys.exit(99)")

        # Isolated group: child dies on SIGTERM while grandchild ignores SIGTERM.
        pid_file = tmp_path / "child.pid"
        sleeper = tmp_path / "sleeper.py"
        sleeper.write_text(
            "import os, subprocess, sys, time\n"
            "gc = subprocess.Popen([sys.executable, '-c', "
            "'import signal, time; signal.signal(signal.SIGTERM, signal.SIG_IGN); "
            "time.sleep(60)'])\n"
            f"tmp_p = {str(pid_file) + '.tmp'!r}\n"
            "with open(tmp_p, 'w') as fh:\n"
            "    fh.write(f'{os.getpid()} {gc.pid}')\n"
            f"os.replace(tmp_p, {str(pid_file)!r})\n"
            "time.sleep(60)\n",
            encoding="utf-8",
        )

        for sig in (signal.SIGTERM, signal.SIGINT):
            if pid_file.exists():
                pid_file.unlink()
            wrapper = subprocess.Popen(
                [
                    sys.executable,
                    str(RUNNER),
                    "--debugger",
                    "lldb",
                    "--",
                    sys.executable,
                    str(sleeper),
                ],
                env=_env_with_path(tmp_path),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
            )
            pids = _wait_pid_file(pid_file)
            wrapper.send_signal(sig)
            wrapper.communicate(timeout=5.0)
            assert wrapper.returncode == 128 + sig
            assert not dbg_log.exists(), f"{sig} must not trigger crash re-run"
            _assert_pids_dead(pids)

        # SIGTERM during a hung debugger re-run kills the debugger and preserves
        # partial backtrace output already written.
        dbg_pid_file = tmp_path / "dbg.pid"
        _make_fake_debugger(
            tmp_path,
            "lldb",
            dbg_log,
            "import os, time\n"
            "sys.stdout.write('frame #0: partial_trace_before_hang\\n')\n"
            "sys.stdout.flush()\n"
            f"tmp_p = {str(dbg_pid_file) + '.tmp'!r}\n"
            "with open(tmp_p, 'w') as fh:\n"
            "    fh.write(str(os.getpid()))\n"
            f"os.replace(tmp_p, {str(dbg_pid_file)!r})\n"
            "time.sleep(60)\n",
        )
        wrapper = subprocess.Popen(
            [
                sys.executable,
                str(RUNNER),
                "--debugger",
                "lldb",
                "--",
                sys.executable,
                "-c",
                "import os, signal; os.kill(os.getpid(), signal.SIGABRT)",
            ],
            env=_env_with_path(tmp_path),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        dbg_pids = _wait_pid_file(dbg_pid_file)
        time.sleep(0.05)
        wrapper.send_signal(signal.SIGTERM)
        out, _ = wrapper.communicate(timeout=5.0)
        assert wrapper.returncode == 128 + signal.SIGTERM
        assert b"frame #0: partial_trace_before_hang" in out
        _assert_pids_dead(dbg_pids)

        # Process-group leader mode (CMake/CTest): SIGKILL to wrapper's process
        # group reaps the direct child without leaving an orphan.
        pgrp_pid_file = tmp_path / "pgrp.pid"
        pgrp_child = tmp_path / "pgrp_child.py"
        pgrp_child.write_text(
            "import os, time\n"
            f"tmp_p = {str(pgrp_pid_file) + '.tmp'!r}\n"
            "with open(tmp_p, 'w') as fh:\n"
            "    fh.write(str(os.getpid()))\n"
            f"os.replace(tmp_p, {str(pgrp_pid_file)!r})\n"
            "time.sleep(60)\n",
            encoding="utf-8",
        )
        wrapper = subprocess.Popen(
            [
                sys.executable,
                str(RUNNER),
                "--debugger",
                "lldb",
                "--",
                sys.executable,
                str(pgrp_child),
            ],
            env=_env_with_path(tmp_path),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            start_new_session=True,
        )
        child_pids = _wait_pid_file(pgrp_pid_file)
        os.killpg(wrapper.pid, signal.SIGKILL)
        wrapper.communicate(timeout=5.0)
        _assert_pids_dead(child_pids)

        # Direct unit check of SIGKILL escalation when child ignores SIGTERM.
        old_grace = rud.KILL_GRACE_SECONDS
        rud.KILL_GRACE_SECONDS = 0.05
        stubborn_ready = tmp_path / "stubborn.pid"
        stubborn_script = tmp_path / "stubborn.py"
        stubborn_script.write_text(
            "import os, signal, time\n"
            "signal.signal(signal.SIGTERM, signal.SIG_IGN)\n"
            f"tmp_p = {str(stubborn_ready) + '.tmp'!r}\n"
            "with open(tmp_p, 'w') as fh:\n"
            "    fh.write(str(os.getpid()))\n"
            f"os.replace(tmp_p, {str(stubborn_ready)!r})\n"
            "time.sleep(60)\n",
            encoding="utf-8",
        )
        try:
            stubborn = subprocess.Popen(
                [sys.executable, str(stubborn_script)],
                start_new_session=True,
            )
            _wait_pid_file(stubborn_ready)
            rud._terminate_child(stubborn, signal.SIGTERM, isolated_group=True)
            assert stubborn.poll() == -signal.SIGKILL
        finally:
            rud.KILL_GRACE_SECONDS = old_grace


def test_macos_one_line_env_forwarding():
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = pathlib.Path(tmp)
        env1 = "FOO=/a/b:/c d/e=f`id`\"q\\s"
        env2 = "BAR=second"
        env_only_one_lines = [
            "--one-line",
            "process launch --environment " + env1,
            "--one-line",
            "process launch --environment " + env2,
        ]
        lldb_one_lines = env_only_one_lines + [
            "--one-line",
            "process launch --environment NOEQUALS",
        ]

        proc = _run_wrapper(
            ["--debugger", "lldb"]
            + lldb_one_lines
            + [
                "--",
                sys.executable,
                "-c",
                "import json, os; print(json.dumps({'FOO': os.environ['FOO'], 'BAR': os.environ['BAR']}))",
            ]
        )
        assert proc.returncode == 0, proc.stderr
        got = json.loads(proc.stdout.decode("utf-8"))
        assert got["FOO"] == "/a/b:/c d/e=f`id`\"q\\s"
        assert got["BAR"] == "second"

        lldb_log = tmp_path / "lldb.json"
        _make_fake_debugger(
            tmp_path,
            "lldb",
            lldb_log,
            "print('stop reason = signal SIGABRT'); sys.exit(1)",
        )
        crash_cmd = [
            sys.executable,
            "-c",
            "import os, signal; os.kill(os.getpid(), signal.SIGABRT)",
        ]
        proc = _run_wrapper(
            ["--debugger", "lldb"] + lldb_one_lines + ["--"] + crash_cmd,
            env=_env_with_path(tmp_path),
        )
        assert proc.returncode == 128 + signal.SIGABRT
        data = json.loads(lldb_log.read_text(encoding="utf-8"))
        argv = data["argv"]
        bp_idx = argv.index("breakpoint set --name main")
        expected_setting = (
            'settings append target.env-vars "FOO=/a/b:/c d/e=f\\`id\\`\\"q\\\\s"'
        )
        assert expected_setting in argv[:bp_idx], argv
        assert 'settings append target.env-vars "BAR=second"' in argv[:bp_idx]
        assert "process launch --environment NOEQUALS" in argv[:bp_idx]
        assert data["env"]["FOO"] == "/a/b:/c d/e=f`id`\"q\\s"

        gdb_log = tmp_path / "gdb.json"
        _make_fake_debugger(
            tmp_path,
            "gdb",
            gdb_log,
            "print('Program received signal SIGABRT'); sys.exit(255)",
        )
        proc = _run_wrapper(
            ["--debugger", "gdb"] + env_only_one_lines + ["--"] + crash_cmd,
            env=_env_with_path(tmp_path),
        )
        assert proc.returncode == 128 + signal.SIGABRT
        data = json.loads(gdb_log.read_text(encoding="utf-8"))
        assert data["env"]["FOO"] == "/a/b:/c d/e=f`id`\"q\\s"
        assert data["env"]["BAR"] == "second"


def test_shell_script_output():
    for dbg in ("lldb", "gdb"):
        proc = subprocess.run(
            [str(TEST_DEBUGGER_SH), dbg],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        assert proc.returncode == 0, proc.stderr
        out = proc.stdout.strip()
        assert shlex.split(out) == ["python3", str(RUNNER), "--debugger", dbg, "--"]
        # full-program-runner treats a quoted single-word token as an unclosed quote.
        if " " not in str(RUNNER):
            assert '"' not in out

    # CDPATH set with a relative script invocation must not corrupt stdout.
    env_cdpath = os.environ.copy()
    env_cdpath["CDPATH"] = "."
    proc = subprocess.run(
        [".ci-scripts/test-debugger.sh", "lldb"],
        cwd=str(SCRIPT_DIR.parent),
        env=env_cdpath,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    assert proc.returncode == 0, proc.stderr
    assert "\n" not in proc.stdout.strip()
    assert shlex.split(proc.stdout.strip()) == [
        "python3",
        str(RUNNER),
        "--debugger",
        "lldb",
        "--",
    ]

    with tempfile.TemporaryDirectory() as tmp:
        space_dir = pathlib.Path(tmp) / "dir with space"
        space_dir.mkdir()
        copied = space_dir / "test-debugger.sh"
        shutil.copy2(TEST_DEBUGGER_SH, copied)
        proc = subprocess.run(
            [str(copied), "lldb"],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        assert proc.returncode == 0, proc.stderr
        out = proc.stdout.strip()
        expected_runner = str(space_dir / "run_under_debugger.py")
        assert f'"{expected_runner}"' in out
        assert shlex.split(out) == [
            "python3",
            expected_runner,
            "--debugger",
            "lldb",
            "--",
        ]

        # Missing python3 on PATH fails clearly with exit 1.
        bash_bin = shutil.which("bash")
        assert bash_bin is not None
        empty_path_env = os.environ.copy()
        empty_path_env["PATH"] = str(pathlib.Path(tmp) / "no-bin")
        proc = subprocess.run(
            [bash_bin, str(TEST_DEBUGGER_SH), "lldb"],
            env=empty_path_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )
        assert proc.returncode == 1
        assert "python3 is required" in proc.stderr

    proc = subprocess.run(
        [str(TEST_DEBUGGER_SH), "bogus"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    assert proc.returncode == 1
    assert "usage:" in proc.stderr


def test_real_debuggers_if_installed():
    # Catch a pass-through signal (SIGUSR2) and keep a second thread alive
    # before crashing with SIGABRT so real lldb/gdb exercise both pass-through
    # and multi-threaded stop headers end-to-end.
    crash_script = (
        "import os, signal, sys, threading, time\n"
        "seen = []\n"
        "signal.signal(signal.SIGUSR2, lambda s, f: seen.append(s))\n"
        "ready = threading.Event()\n"
        "def bg():\n"
        "    ready.set()\n"
        "    time.sleep(5)\n"
        "t = threading.Thread(target=bg, daemon=True)\n"
        "t.start()\n"
        "ready.wait()\n"
        "os.kill(os.getpid(), signal.SIGUSR2)\n"
        "print('ENV=' + os.environ.get('TEST_VAR', ''), flush=True)\n"
        "print('SEEN=' + str(len(seen)), flush=True)\n"
        "os.kill(os.getpid(), signal.SIGABRT)\n"
    )
    with tempfile.TemporaryDirectory() as tmp:
        crash_file = pathlib.Path(tmp) / "crash.py"
        crash_file.write_text(crash_script, encoding="utf-8")
        crash_cmd = [sys.executable, str(crash_file)]
        ran = []

        if shutil.which("lldb"):
            env_val = "hello world:1=2`id`"
            proc = _run_wrapper(
                [
                    "--debugger",
                    "lldb",
                    "--one-line",
                    f"process launch --environment TEST_VAR={env_val}",
                    "--",
                ]
                + crash_cmd
            )
            assert proc.returncode == 128 + signal.SIGABRT
            combined = proc.stdout + proc.stderr
            assert b"exited with status = " not in combined
            assert f"ENV={env_val}".encode("utf-8") in combined
            assert b"SEEN=1" in combined
            assert b"SIGABRT" in combined
            assert b"frame #" in combined
            assert b"did not reproduce" not in proc.stderr
            ran.append("lldb")

        if shutil.which("gdb"):
            proc = _run_wrapper(["--debugger", "gdb", "--"] + crash_cmd)
            assert proc.returncode == 128 + signal.SIGABRT
            combined = proc.stdout + proc.stderr
            assert b"SEEN=1" in combined
            assert b"SIGABRT" in combined
            assert b"#0 " in combined
            assert b"did not reproduce" not in proc.stderr
            ran.append("gdb")

        return ran


def main():
    tests = [
        test_parse_args_and_helpers,
        test_passing_and_normal_nonzero_skip_debugger,
        test_direct_spawn_oserror,
        test_sigkill_skips_debugger_rerun,
        test_signal_crash_invokes_lldb_and_gdb_with_exact_flags,
        test_intermittent_crash_scrubs_exit_status_and_fails,
        test_gdb_reproduction_and_non_reproduction,
        test_non_utf8_debugger_output,
        test_missing_debugger_on_crash,
        test_signal_teardown_and_streaming_preservation,
        test_macos_one_line_env_forwarding,
        test_shell_script_output,
    ]
    failed = 0
    for fn in tests:
        try:
            fn()
        except Exception as exc:
            failed += 1
            sys.stderr.write(f"FAIL {fn.__name__}: {exc!r}\n")

    real_ran = []
    try:
        real_ran = test_real_debuggers_if_installed()
    except Exception as exc:
        failed += 1
        sys.stderr.write(f"FAIL test_real_debuggers_if_installed: {exc!r}\n")

    total = len(tests) + 1
    if failed:
        print(f"run_under_debugger_test: {failed}/{total} failed")
        return 1
    real_str = ",".join(real_ran) if real_ran else "none"
    print(f"run_under_debugger_test: {total}/{total} passed (real debuggers: {real_str})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
