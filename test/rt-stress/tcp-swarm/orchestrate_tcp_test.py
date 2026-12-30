#!/usr/bin/env python3
"""Unit tests for the pure pieces of orchestrate_tcp.py.

Self-contained (no pytest): `python3 orchestrate_tcp_test.py`, exits 0 on pass /
1 on failure. Run in CI by lint-python.yml, which discovers every `*_test.py`.
"""
import os
import sys

import orchestrate_tcp as o

FAILURES = []


def check(name, condition):
    if condition:
        print("ok   - " + name)
    else:
        print("FAIL - " + name)
        FAILURES.append(name)


def test_resolve_config_deterministic():
    # --replay reproduces a failure by re-running its seed, so a seed must always
    # draw the same workload.
    check("resolve_config is deterministic",
          o.resolve_config(7, 8) == o.resolve_config(7, 8))


def test_clamp_run():
    # Worst-case draw is trimmed under both ceilings, keeping connections + payload.
    c, m = o.clamp_run(100000, 64, 65536)
    check("clamp: worst case stays under the byte ceiling",
          (c * m * 65536) <= o.RUN_MAX_BYTES)
    check("clamp: worst case stays under the exchange ceiling",
          (c * m) <= o.RUN_MAX_EXCHANGES)
    check("clamp: leaves at least one message", m >= 1)
    # A 64 KiB worst case can't keep all 100k connections under the byte ceiling
    # (100k * 64 KiB > 4 GB even at one message), so connections is trimmed as a
    # last resort -- to exactly the largest count that fits the byte ceiling, never
    # below the MIN_CONNECTIONS floor.
    expected_c = max(o.MIN_CONNECTIONS, o.RUN_MAX_BYTES // (m * 65536))
    check("clamp: trims connections to the largest that fits the byte ceiling",
          (c == expected_c) and (c >= o.MIN_CONNECTIONS))
    # When connections * payload fits under the ceiling, connections is kept and
    # only messages are trimmed.
    ck_c, _ = o.clamp_run(50000, 64, 1024)
    check("clamp: keeps connections when they fit under the ceiling",
          ck_c == 50000)
    # A small config is left untouched.
    check("clamp: small config unchanged", o.clamp_run(500, 2, 64) == (500, 2))
    # The MIN_CONNECTIONS floor holds even when the byte ceiling would trim below
    # it (a pathological payload no real draw produces, but the guard must hold).
    huge_payload = o.RUN_MAX_BYTES  # one such connection already blows the ceiling
    fc, fm = o.clamp_run(100000, 1, huge_payload)
    check("clamp: never trims connections below the MIN_CONNECTIONS floor",
          fc == o.MIN_CONNECTIONS and fm >= 1)
    # Every drawn seed is under both ceilings after the clamp.
    over = 0
    for seed in range(1000):
        w = o.resolve_config(seed, 8)["workload"]
        c, m, p = w["connections"], w["messages"], max(1, w["payload-size"])
        if (c * m > o.RUN_MAX_EXCHANGES) or (c * m * p > o.RUN_MAX_BYTES):
            over += 1
    check("clamp: no drawn seed exceeds the ceilings", over == 0)


def test_memory_budget():
    # No drawn config may exceed the memory budget. A draw over the RLIMIT_AS cap gets
    # killed by the runtime's own out-of-memory abort -- a false failure that reads
    # like a runtime crash. Also confirm the budget isn't vacuous: some draws land near
    # the ceiling, so it is a tight bound, not a ceiling nothing reaches.
    over = 0
    binds = 0
    for seed in range(5000):
        w = o.resolve_config(seed, 8)["workload"]
        peak = o.est_peak_bytes(
            w["concurrency"], w["messages"], w["payload-size"],
            w["write-shape"] == "writev", w["writev-chunks"],
            w["read-buffer-size"], w["connections"])
        if peak > o.MEM_BUDGET_BYTES:
            over += 1
        if peak > (o.MEM_BUDGET_BYTES * 9) // 10:
            binds += 1
    check("memory: no drawn config exceeds the budget", over == 0)
    check("memory: the budget binds (some draws land near the ceiling)", binds > 0)


def test_memory_budget_trims():
    # The fit helpers -- the building block of the rotating draw -- trim a value that
    # would break the budget down to the largest one that fits (never below the
    # minimum) and leave a fitting value alone.
    dp = o.DEFAULT_PROFILE
    read_buffers = dp["read_buffer_sizes"]
    mins = {"connections": o.MIN_CONNECTIONS, "concurrency": min(dp["concurrency"]),
            "messages": dp["message_buckets"]["small"][0],
            "payload": min(dp["payload_sizes"]),
            "writev_chunks": min(dp["writev_chunks"]),
            "read_buffer": min(read_buffers), "use_writev": True}
    check("fit_discrete: a fitting value passes through unchanged",
          o._fit_discrete("read_buffer", 65536, mins, read_buffers) == 65536)
    # With connections at the max, a 64 KiB read buffer blows the budget -> trimmed to
    # a smaller listed value. Boundary: the trimmed value fits and the NEXT larger
    # listed value would not (so the helper returns the largest that fits, not any).
    loaded = dict(mins, connections=100000)
    trimmed = o._fit_discrete("read_buffer", 65536, loaded, read_buffers)
    nxt = read_buffers[read_buffers.index(trimmed) + 1]
    check("fit_discrete: trims to the largest listed value that fits (next would not)",
          trimmed < 65536
          and o.est_peak_bytes(**dict(loaded, read_buffer=trimmed))
          <= o.MEM_BUDGET_BYTES < o.est_peak_bytes(**dict(loaded, read_buffer=nxt)))
    # Continuous: a huge connection count is trimmed when the read buffer is large,
    # never below the MIN_CONNECTIONS floor. Boundary: fc fits and fc+1 does not, so
    # the binary search returns the exact largest fitting integer (catches an off-by-one
    # in the comparison).
    big_rb = dict(mins, read_buffer=65536)
    fc = o._fit_continuous("connections", 100000, big_rb, o.MIN_CONNECTIONS)
    check("fit_continuous: trims to the exact budget boundary (fc fits, fc+1 doesn't)",
          o.MIN_CONNECTIONS <= fc < 100000
          and o.est_peak_bytes(**dict(big_rb, connections=fc))
          <= o.MEM_BUDGET_BYTES < o.est_peak_bytes(**dict(big_rb, connections=fc + 1)))


def test_est_peak_bytes_monotonic():
    # The fit helpers' binary search / list scan are correct only if est_peak_bytes is
    # non-decreasing in the swept lever. Guard that: a future non-monotonic cost term
    # would break the search silently. Sweep each lever across its domain with the
    # others fixed at a mid value.
    base = {"connections": 10000, "concurrency": 32, "messages": 8, "payload": 1024,
            "writev_chunks": 64, "read_buffer": 16384, "use_writev": True}
    domains = {"connections": range(100, 100001, 2500),
               "concurrency": o.DEFAULT_PROFILE["concurrency"],
               "messages": range(1, 65),
               "payload": o.DEFAULT_PROFILE["payload_sizes"],
               "writev_chunks": o.DEFAULT_PROFILE["writev_chunks"],
               "read_buffer": o.DEFAULT_PROFILE["read_buffer_sizes"]}
    non_monotone = []
    for lever, values in domains.items():
        prev = None
        for v in values:
            e = o.est_peak_bytes(**dict(base, **{lever: v}))
            if prev is not None and e < prev:
                non_monotone.append(lever)
            prev = e
    check("est_peak_bytes is non-decreasing in every lever: "
          + (", ".join(sorted(set(non_monotone))) if non_monotone else "all monotone"),
          not non_monotone)


def test_memory_budget_rotates_the_trimmed_lever():
    # Two properties, together the rotation:
    #   (a) every memory lever reaches its largest value on some seed -- so a large
    #       draw is never impossible for any of them (the swarm stays a swarm).
    #   (b) every memory lever is trimmed below its rolled value on some seed.
    # (b) is the rotation, and it holds for all six levers ONLY because the draw order
    # is shuffled per seed. Under a fixed order only the LAST levers drawn ever trim --
    # connections/concurrency/messages/payload would never trim -- so replacing the
    # shuffle with identity fails this test. Trims are observed by wrapping the two fit
    # helpers (they are where a value gets clamped down); the wrappers consume no rng,
    # so the draw is unchanged.
    levers = ("connections", "concurrency", "messages", "payload",
              "writev_chunks", "read_buffer")
    reached = {k: False for k in levers}
    trimmed = {k: False for k in levers}
    orig_d, orig_c = o._fit_discrete, o._fit_continuous

    def wrap_d(key, drawn, chosen, values):
        got = orig_d(key, drawn, chosen, values)
        if got != drawn:
            trimmed[key] = True
        return got

    def wrap_c(key, drawn, chosen, floor):
        got = orig_c(key, drawn, chosen, floor)
        if got != drawn:
            trimmed[key] = True
        return got

    o._fit_discrete, o._fit_continuous = wrap_d, wrap_c
    try:
        for seed in range(4000):
            w = o.resolve_config(seed, 8)["workload"]
            if w["concurrency"] == max(o.DEFAULT_PROFILE["concurrency"]):
                reached["concurrency"] = True
            if w["payload-size"] == max(o.DEFAULT_PROFILE["payload_sizes"]):
                reached["payload"] = True
            if w["writev-chunks"] == max(o.DEFAULT_PROFILE["writev_chunks"]):
                reached["writev_chunks"] = True
            if w["read-buffer-size"] == max(o.DEFAULT_PROFILE["read_buffer_sizes"]):
                reached["read_buffer"] = True
            if w["connections"] > o.DEFAULT_PROFILE["connection_buckets"]["medium"][1]:
                reached["connections"] = True   # into the large connection bucket
            if w["messages"] == o.DEFAULT_PROFILE["message_buckets"]["large"][1]:
                reached["messages"] = True
    finally:
        o._fit_discrete, o._fit_continuous = orig_d, orig_c
    never_large = [k for k, v in reached.items() if not v]
    never_trimmed = [k for k, v in trimmed.items() if not v]
    check("memory: every lever reaches large on some seed: "
          + (", ".join(never_large) + " never do" if never_large else "all do"),
          not never_large)
    check("memory: every lever is trimmed on some seed (the shuffle rotates the "
          "trim): " + (", ".join(never_trimmed) + " never trim" if never_trimmed
                       else "all trim"),
          not never_trimmed)


def test_resolve_config_coverage_and_invariants():
    write_shapes = set()
    closes = set()
    expect_states = set()
    chunk_vals = set()
    yield_vals = set()
    multibatch_seeds = 0
    noscale = pin = pinasio = noblock = 0
    invariants = True
    for seed in range(500):
        c = o.resolve_config(seed, 8)
        w, r = c["workload"], c["runtime"]
        write_shapes.add(w["write-shape"])
        closes.add(w["close"])
        expect_states.add(w["expect"] > 0)
        chunk_vals.add(w["writev-chunks"])
        yield_vals.add(w["yield-after-reading"])
        # A vectored send whose non-empty buffer count exceeds POSIX IOV_MAX
        # (1024) reaches the multi-batch send path. That needs writev,
        # writev-chunks > 1024, and payload >= chunks (so no buffer is empty), so
        # the draw must keep that combination reachable or the path goes untested.
        # (IOV_MAX here is the POSIX value.)
        iov_max = 1024
        chunks = w["writev-chunks"]
        if (w["write-shape"] == "writev" and chunks > iov_max
                and w["payload-size"] >= chunks):
            multibatch_seeds += 1
        noscale += 1 if r.get("ponynoscale") else 0
        pin += 1 if r.get("ponypin") else 0
        pinasio += 1 if r.get("ponypinasio") else 0
        noblock += 1 if r.get("ponynoblock") else 0
        # Invariants the engine relies on.
        if w["expect"] > w["read-buffer-size"]:
            invariants = False           # expect() errors above the read buffer
        if w["expect"] not in (0, min(w["payload-size"], w["read-buffer-size"])):
            invariants = False
        # Framed reads must consume a whole number of frames, or the trailing
        # partial frame is withheld forever and the connection never completes
        # (a hang). expect divides payload (all sizes are powers of two), so this
        # holds by construction -- assert it so a future size change that breaks
        # it fails here instead of hanging a CI run.
        if w["expect"] > 0 and (w["payload-size"] * w["messages"]) % w["expect"]:
            invariants = False
        if w["concurrency"] not in o.DEFAULT_PROFILE["concurrency"]:
            invariants = False
        if w["payload-size"] not in o.DEFAULT_PROFILE["payload_sizes"]:
            invariants = False
        if w["read-buffer-size"] not in o.DEFAULT_PROFILE["read_buffer_sizes"]:
            invariants = False
        if w["write-shape"] not in o.DEFAULT_PROFILE["write_shapes"]:
            invariants = False
        if w["writev-chunks"] not in o.DEFAULT_PROFILE["writev_chunks"]:
            invariants = False
        if w["close"] not in o.DEFAULT_PROFILE["close_kinds"]:
            invariants = False
        if not (1 <= r["ponymaxthreads"] <= 8):
            invariants = False
        cb = o.DEFAULT_PROFILE["connection_buckets"]
        clo, chi = cb["small"][0], cb["large"][1]
        if not (clo <= w["connections"] <= chi):
            invariants = False
        if r.get("ponypinasio") and not r.get("ponypin"):
            invariants = False           # pinasio requires pin
    check("both write shapes appear", write_shapes == {"write", "writev"})
    # Hardcoded literal (not derived from the profile list) so narrowing the list is
    # caught here, matching the sibling write-shape/close checks.
    check("all writev-chunk counts appear", chunk_vals == {4, 64, 2048})
    # Hardcoded literal for the same reason as writev-chunks above: narrowing
    # YIELD_SIZES should trip this, not pass by tautology.
    check("all yield-after-reading sizes appear", yield_vals == {64, 1024, 16384})
    check("multi-batch writev is reachable by the draw", multibatch_seeds > 0)
    check("both close kinds appear", closes == {"graceful", "hard"})
    check("expect appears both on and off", expect_states == {True, False})
    check("ponynoscale is drawn sometimes and not always",
          0 < noscale < 500)
    check("ponypin and ponypinasio both appear", pin > 0 and pinasio > 0)
    check("ponynoblock is drawn sometimes and not always",
          0 < noblock < 500)
    check("per-seed invariants hold across 500 seeds", invariants)


def test_max_connections_cap():
    # The cap (Windows CI) only lowers connections to min(drawn, cap) and touches
    # nothing else in the draw. Also confirm it isn't vacuous -- some seeds draw
    # more than the cap.
    ok = True
    capped_any = False
    for seed in range(300):
        base = o.resolve_config(seed, 8)
        capped = o.resolve_config(seed, 8, max_connections=1000)
        if capped["workload"]["connections"] != min(
                base["workload"]["connections"], 1000):
            ok = False
        if base["workload"]["connections"] > 1000:
            capped_any = True
        b = {k: v for k, v in base["workload"].items() if k != "connections"}
        c = {k: v for k, v in capped["workload"].items() if k != "connections"}
        if (b != c) or (base["runtime"] != capped["runtime"]):
            ok = False
    check("max_connections: caps to min(drawn, cap), nothing else moves", ok)
    check("max_connections: actually caps some seeds (not vacuous)", capped_any)


def test_macos_draw_from_own_sets():
    # macOS draws every field from its own profile lists, not the default's -- there is
    # no reshape, nothing is drawn then modified. So every macOS workload lands in those
    # lists, and the per-connection byte total stays under the freeze-free ceiling the
    # lists were measured to bound (largest payload * largest messages). The draw is
    # deterministic per seed (so --replay holds) and remaps freely relative to the
    # default -- the profiles are separate, so nothing here is compared to the default
    # draw. The coverage flags confirm the lists are exercised.
    mp = o.WORKLOAD_PROFILES["macos"]
    max_total = max(mp["payload_sizes"]) * mp["message_buckets"]["large"][1]
    msg_hi = mp["message_buckets"]["large"][1]
    ok = True
    payloads = set()
    rbufs = set()
    yields = set()
    concs = set()
    closes = set()
    expect_states = set()
    msg_hit_max = False
    for seed in range(500):
        mac = o.resolve_config(seed, 8, profile="macos")
        mw = mac["workload"]
        p, rb = mw["payload-size"], mw["read-buffer-size"]
        # Deterministic per seed.
        if o.resolve_config(seed, 8, profile="macos") != mac:
            ok = False
        # Every field is drawn from macOS's own lists.
        if mw["write-shape"] != "write":
            ok = False
        if p not in mp["payload_sizes"]:
            ok = False
        if rb not in mp["read_buffer_sizes"]:
            ok = False
        if mw["yield-after-reading"] not in mp["yield_sizes"]:
            ok = False
        if mw["writev-chunks"] not in mp["writev_chunks"]:
            ok = False
        if mw["concurrency"] not in mp["concurrency"]:
            ok = False
        if mw["close"] not in mp["close_kinds"]:
            ok = False
        # messages: clamp_run may trim, so 1..msg_hi; the read buffer out-drains any
        # payload (min read buffer >= 2 * max payload); the total stays freeze-free;
        # expect is off or a valid frame no larger than the read buffer.
        if not (1 <= mw["messages"] <= msg_hi):
            ok = False
        if rb < 2 * p:
            ok = False
        if p * mw["messages"] > max_total:
            ok = False
        if mw["expect"] not in (0, min(p, rb)):
            ok = False
        payloads.add(p)
        rbufs.add(rb)
        yields.add(mw["yield-after-reading"])
        concs.add(mw["concurrency"])
        closes.add(mw["close"])
        expect_states.add(mw["expect"] > 0)
        msg_hit_max = msg_hit_max or (mw["messages"] == msg_hi)
    check("macOS draw: deterministic, every field drawn from macOS's own lists, and "
          "the per-connection total stays freeze-free", ok)
    check("macOS draw: every payload size appears",
          payloads == set(mp["payload_sizes"]))
    check("macOS draw: both read buffers appear",
          rbufs == set(mp["read_buffer_sizes"]))
    check("macOS draw: both yields appear", yields == set(mp["yield_sizes"]))
    check("macOS draw: every concurrency appears",
          concs == set(mp["concurrency"]))
    check("macOS draw: both close kinds appear", closes == set(mp["close_kinds"]))
    check("macOS draw: expect appears both on and off",
          expect_states == {True, False})
    check("macOS draw: the largest message count is reached (%d)" % msg_hi,
          msg_hit_max)


def test_ponymaxthreads_is_last_and_host_dependent():
    # Everything but --ponymaxthreads must be identical across host core counts;
    # only the last draw (ponymaxthreads) may differ. This is what lets the draw
    # order stay stable across hosts.
    stable = True
    differed = 0
    bounded_low = True
    exceeded_low = False
    for seed in range(200):
        a = o.resolve_config(seed, 4)
        b = o.resolve_config(seed, 64)
        if a["workload"] != b["workload"]:
            stable = False
        ra = dict(a["runtime"])
        rb = dict(b["runtime"])
        ta = ra.pop("ponymaxthreads", None)
        tb = rb.pop("ponymaxthreads", None)
        if ra != rb:
            stable = False
        if ta != tb:
            differed += 1
        if not (1 <= ta <= 4):
            bounded_low = False          # bounded by the smaller core count
        if tb > 4:
            exceeded_low = True          # the larger count reaches higher
    check("only ponymaxthreads varies with the core count", stable)
    # The host-dependence isn't vacuous: ponymaxthreads is bounded by the core
    # count, and a larger count actually produces larger draws for some seeds.
    check("ponymaxthreads is bounded by the (smaller) core count", bounded_low)
    check("ponymaxthreads genuinely differs across core counts",
          differed > 0 and exceeded_low)


def test_resolve_seeds():
    # Seed selection: which seeds a run actually executes. A bug here silently runs
    # the wrong set. The argparse group makes the selectors mutually exclusive, so
    # each is exercised alone.
    import contextlib
    import io
    from types import SimpleNamespace

    def ns(**kw):
        base = dict(master_seed=None, replay=None, count=None, seeds=None, start=0)
        base.update(kw)
        return SimpleNamespace(**base)

    check("resolve_seeds: --master-seed runs just that seed",
          o.resolve_seeds(ns(master_seed=5)) == [5])
    check("resolve_seeds: --replay runs just that seed",
          o.resolve_seeds(ns(replay=9)) == [9])
    check("resolve_seeds: --count runs a range from --start",
          o.resolve_seeds(ns(count=3, start=10)) == [10, 11, 12])
    check("resolve_seeds: --seeds parses a CSV list",
          o.resolve_seeds(ns(seeds="1,2,3")) == [1, 2, 3])
    check("resolve_seeds: no selector runs the single --start seed",
          o.resolve_seeds(ns(start=7)) == [7])
    # A non-integer token in --seeds dies rather than running a wrong set silently.
    threw = False
    try:
        with contextlib.redirect_stderr(io.StringIO()):
            o.resolve_seeds(ns(seeds="1,x,3"))
    except SystemExit:
        threw = True
    check("resolve_seeds: a non-integer in --seeds dies", threw)


def test_validate_args():
    # The run-argument guards: reject combinations that would silently misbehave --
    # a hang misclassified, a healthy run false-killed, or the memory cap disabled.
    import contextlib
    import io

    def dies(**kw):
        base = dict(no_progress_seconds=300, timeout_seconds=6000,
                    mem_limit_mb=8192, max_connections=None)
        base.update(kw)
        threw = False
        try:
            with contextlib.redirect_stderr(io.StringIO()):
                o.validate_args(**base)
        except SystemExit:
            threw = True
        return threw

    check("validate_args: valid defaults pass", not dies())
    check("validate_args: --max-connections <= 0 dies", dies(max_connections=0))
    check("validate_args: --no-progress-seconds at the 5s heartbeat dies",
          dies(no_progress_seconds=5))
    check("validate_args: --timeout-seconds <= --no-progress-seconds dies",
          dies(timeout_seconds=300, no_progress_seconds=300))
    check("validate_args: negative --mem-limit-mb dies", dies(mem_limit_mb=-1))
    check("validate_args: --mem-limit-mb 0 is allowed (explicit disable)",
          not dies(mem_limit_mb=0))


def test_build_argv():
    config = {
        "master_seed": 0,
        "workload": {"connections": 10, "payload-size": 64},
        "runtime": {"ponynoscale": True, "ponymaxthreads": 3},
    }
    argv = o.build_argv("/bin/tcp_swarm", config)
    check("build_argv: binary first", argv[0] == "/bin/tcp_swarm")
    check("build_argv: workload as --key value",
          "--connections" in argv and argv[argv.index("--connections") + 1] == "10")
    check("build_argv: True flag is bare", "--ponynoscale" in argv
          and "True" not in argv)
    check("build_argv: valued runtime flag",
          argv[argv.index("--ponymaxthreads") + 1] == "3")


def test_parse_result():
    out = ("RESULT connections=300 spawned=300 completed=298 failed=2 "
           "verified=298 mismatched=0\nPASS")
    parsed = o.parse_result(out)
    check("parse_result: reads the tally",
          parsed == {"connections": 300, "spawned": 300, "completed": 298,
                     "failed": 2, "verified": 298, "mismatched": 0})
    check("parse_result: empty on garbage", o.parse_result("nothing here") == {})
    # The FAIL line repeats `connect_failed=`. `failed=` must match the key as a
    # whole token, not as the tail of `connect_failed=`. This adversarial string
    # puts a differing `connect_failed=` FIRST so an unanchored match would read
    # the wrong number -- the \b anchor makes it skip to the real `failed=`.
    adversarial = "connect_failed=99 verified=288 failed=10 mismatched=2"
    pf = o.parse_result(adversarial)
    check("parse_result: failed matches the key, not connect_failed",
          pf["failed"] == 10)


def test_lldb_argv():
    argv = o.lldb_argv("/usr/bin/lldb", ["/bin/tcp_swarm", "--connections", "1"])
    joined = " ".join(argv)
    check("lldb_argv: --batch present", "--batch" in argv)
    check("lldb_argv: captures a backtrace on crash", "bt all" in argv)
    sep = argv.index("--")
    check("lldb_argv: engine argv follows --",
          argv[sep + 1:] == ["/bin/tcp_swarm", "--connections", "1"])
    if os.name == "posix":
        check("lldb_argv (posix): passes SIGUSR2 through",
              "process handle SIGUSR2 --pass true --stop false" in joined)


def test_lldb_exit_code():
    out = "Process 12345 exited with status = 0 (0x00000000)"
    check("lldb_exit_code: reads a clean exit", o.lldb_exit_code(out) == 0)
    check("lldb_exit_code: reads a non-zero exit",
          o.lldb_exit_code("Process 9 exited with status = 1") == 1)
    check("lldb_exit_code: reads a negative exit (Windows)",
          o.lldb_exit_code(
              "Process 9 exited with status = -1 (0xffffffff)") == -1)
    check("lldb_exit_code: None when the line is absent",
          o.lldb_exit_code("no exit line here") is None)


def test_watchdog_kill_reason():
    # No-progress: the completed count last advanced longer ago than the window --
    # a hang.
    check("watchdog: no_progress when done stalls past the window",
          o._watchdog_kill_reason(now=1000, start=0, last_progress=699,
                                  timeout=6000, no_progress_seconds=300)
          == "no_progress")
    # Backstop: progress is fresh, but the run has passed the absolute cap -- a
    # healthy over-long run, stopped but not failed.
    check("watchdog: backstop when still advancing past the cap",
          o._watchdog_kill_reason(now=7000, start=0, last_progress=6900,
                                  timeout=6000, no_progress_seconds=300)
          == "backstop")
    # Healthy: recent progress, well inside the cap.
    check("watchdog: None when progressing inside the cap",
          o._watchdog_kill_reason(now=100, start=0, last_progress=100,
                                  timeout=6000, no_progress_seconds=300) is None)
    # A stall that is also past the cap is a hang, not a backstop: no_progress is
    # checked first, so a stuck run past the cap still fails.
    check("watchdog: a stall past the cap is a hang, not a backstop",
          o._watchdog_kill_reason(now=7000, start=0, last_progress=6000,
                                  timeout=6000, no_progress_seconds=300)
          == "no_progress")
    # Boundaries: the checks are strict `>`, so a gap or elapsed time exactly at the
    # threshold does NOT fire; one second past does.
    check("watchdog: a gap exactly at the window does not fire",
          o._watchdog_kill_reason(now=300, start=0, last_progress=0,
                                  timeout=6000, no_progress_seconds=300) is None)
    check("watchdog: one past the window fires no_progress",
          o._watchdog_kill_reason(now=301, start=0, last_progress=0,
                                  timeout=6000, no_progress_seconds=300)
          == "no_progress")
    check("watchdog: elapsed exactly at the backstop does not fire",
          o._watchdog_kill_reason(now=6000, start=0, last_progress=6000,
                                  timeout=6000, no_progress_seconds=300) is None)
    check("watchdog: one past the backstop fires backstop",
          o._watchdog_kill_reason(now=6001, start=0, last_progress=6001,
                                  timeout=6000, no_progress_seconds=300)
          == "backstop")


def test_parse_done():
    # A heartbeat line yields its completed count; anything else yields None.
    check("parse_done: reads the count from a heartbeat",
          o._parse_done(b"HEARTBEAT done=1234 of 44688\n") == 1234)
    check("parse_done: None on the RESULT line",
          o._parse_done(b"RESULT connections=500 completed=500\n") is None)
    check("parse_done: None on a bare done= without the HEARTBEAT prefix",
          o._parse_done(b"done=5 but not a heartbeat\n") is None)


def test_is_progress():
    # The discriminator: progress is the completed count EXCEEDING the max seen, not
    # any output. A frozen count (heartbeats still printing) or an absent count is not
    # progress -- which is how a streaming-but-stalled run is caught as a hang.
    check("is_progress: the first count seen is progress (from the -1 sentinel)",
          o._is_progress(0, -1))
    check("is_progress: a rising count is progress", o._is_progress(6, 5))
    check("is_progress: a frozen count is not progress", not o._is_progress(5, 5))
    check("is_progress: a lower count is not progress", not o._is_progress(3, 5))
    check("is_progress: a non-heartbeat line (None) is not progress",
          not o._is_progress(None, 5))


def test_classify_outcome():
    check("classify: no_progress -> hang",
          o._classify_outcome("no_progress", None) == "hang")
    check("classify: backstop -> incomplete",
          o._classify_outcome("backstop", None) == "incomplete")
    check("classify: clean exit 0 -> pass",
          o._classify_outcome(None, 0) == "pass")
    check("classify: clean non-zero exit -> fail",
          o._classify_outcome(None, 1) == "fail")
    check("classify: signal death (negative rc) -> fail",
          o._classify_outcome(None, -11) == "fail")


def test_is_failure():
    check("is_failure: fail is a failure", o._is_failure("fail"))
    check("is_failure: hang is a failure", o._is_failure("hang"))
    check("is_failure: pass is not a failure", not o._is_failure("pass"))
    check("is_failure: incomplete is not a failure",
          not o._is_failure("incomplete"))


class _FakeStream:
    def __init__(self, lines):
        self._lines = list(lines)

    def readline(self):
        return self._lines.pop(0) if self._lines else b""

    def close(self):
        pass


class _FakeProc:
    """A subprocess stand-in for _watch_for_progress: poll() returns None while
    `alive_polls` remain (the run is going), then the exit code."""
    def __init__(self, out, err, alive_polls, returncode=0):
        self.stdout = _FakeStream(out)
        self.stderr = _FakeStream(err)
        self._alive = alive_polls
        self.returncode = returncode

    def poll(self):
        if self._alive > 0:
            self._alive -= 1
            return None
        return self.returncode

    def wait(self):
        self._alive = 0
        return self.returncode


def test_watch_for_progress():
    # Progress is the HEARTBEAT `done=` count RISING, not raw output -- so a run that
    # keeps printing heartbeats with a frozen count is a hang, and one whose count
    # rises is spared. Drive _watch_for_progress with a fake process and an injected
    # clock (no real waiting). _kill_process_tree is stubbed to just record the kill.
    real_kill = o._kill_process_tree
    killed = []
    o._kill_process_tree = lambda p: killed.append(p)
    try:
        # Clean completion: the process exits, both streams drain, the exit code
        # passes through with no kill reason, and nothing is killed.
        proc = _FakeProc([b"HEARTBEAT done=1 of 10\n", b"RESULT connections=10\n"],
                         [b"(lldb) run\n"], alive_polls=0, returncode=0)
        reason, rc, out, err = o._watch_for_progress(
            proc, 6000, 300, poll=lambda: 0.0, sleep=lambda _s: None)
        check("watch: a clean run has no kill reason", reason is None)
        check("watch: a clean run's exit code passes through", rc == 0)
        check("watch: a clean run drains stdout", "RESULT" in out)
        check("watch: a clean run drains stderr", "lldb" in err)
        check("watch: a clean run is not killed", not killed)

        # A run that keeps printing heartbeats but whose `done` count never rises past
        # its first value is a hang: the injected sleep runs the clock past the
        # no-progress window and it is killed. This exercises the threaded kill path
        # and the return contract; the done-vs-output discriminator itself is pinned by
        # test_is_progress, since this fake delivers all lines at clock 0.
        clock = [0.0]

        def advance(_s):
            clock[0] += 1000.0

        frozen = [b"HEARTBEAT done=5 of 10\n"] * 4
        proc2 = _FakeProc(frozen, [], alive_polls=1000, returncode=0)
        reason2, rc2, _o, _e = o._watch_for_progress(
            proc2, 6000, 300, poll=lambda: clock[0], sleep=advance)
        check("watch: heartbeats with a frozen done count is a hang",
              reason2 == "no_progress")
        check("watch: a hung run is killed", len(killed) == 1)
        check("watch: a hung run has no returncode", rc2 is None)

        # A run whose clock stays inside the no-progress window each step is spared and
        # completes cleanly (no kill reason) -- the watchdog kills only on a gap past
        # the window or on the backstop.
        clock3 = [0.0]

        def small_advance(_s):
            clock3[0] += 100.0  # < the 300s window per step

        proc3 = _FakeProc([b"HEARTBEAT done=1 of 10\n"], [], alive_polls=2,
                          returncode=0)
        reason3, rc3, _o3, _e3 = o._watch_for_progress(
            proc3, 6000, 300, poll=lambda: clock3[0], sleep=small_advance)
        check("watch: a run advancing inside the window completes",
              (reason3 is None) and (rc3 == 0))
        check("watch: a spared run is not killed", len(killed) == 1)
    finally:
        o._kill_process_tree = real_kill


_MIN_CONFIG = {"master_seed": 0, "workload": {"connections": 1}, "runtime": {}}


def _fake_capture(kill_reason, returncode, stdout, stderr=""):
    """A stand-in for o._capture that returns crafted output, so the run classifiers
    can be tested without launching a process."""
    return lambda *a, **k: (kill_reason, returncode, stdout, stderr)


def test_run_once():
    real = o._capture
    try:
        o._capture = _fake_capture(None, 0, "ok")
        r = o.run_once("/bin/x", _MIN_CONFIG, 6000, None, 300)
        check("run_once: clean exit 0 -> pass",
              r.outcome == "pass" and r.returncode == 0 and r.signal is None)
        o._capture = _fake_capture(None, 1, "", "mismatch")
        r = o.run_once("/bin/x", _MIN_CONFIG, 6000, None, 300)
        check("run_once: clean exit 1 -> fail",
              r.outcome == "fail" and r.returncode == 1)
        o._capture = _fake_capture(None, -11, "", "")
        r = o.run_once("/bin/x", _MIN_CONFIG, 6000, None, 300)
        check("run_once: a negative code -> fail with signal number 11",
              r.outcome == "fail" and r.signal == 11)
        o._capture = _fake_capture("no_progress", None, "", "")
        r = o.run_once("/bin/x", _MIN_CONFIG, 6000, None, 300)
        check("run_once: a no-progress kill -> hang (a failure)",
              r.outcome == "hang" and o._is_failure(r.outcome))
        o._capture = _fake_capture("backstop", None, "", "")
        r = o.run_once("/bin/x", _MIN_CONFIG, 6000, None, 300)
        check("run_once: a backstop kill -> incomplete (NOT a failure)",
              r.outcome == "incomplete" and not o._is_failure(r.outcome))
    finally:
        o._capture = real


def test_run_under_lldb():
    # The load-bearing classification under lldb (the path CI actually runs): a kill
    # reason maps to hang/incomplete ahead of any crash parsing; a clean exit is
    # classified from the lldb crash-signal name or the exit-status line.
    real = o._capture
    try:
        o._capture = _fake_capture(None, 0, "Process 7 exited with status = 0 (0x0)")
        r = o.run_under_lldb("/bin/x", "lldb", _MIN_CONFIG, 6000, None, 300)
        check("run_under_lldb: clean exit 0 -> pass",
              r.outcome == "pass" and r.returncode == 0)
        o._capture = _fake_capture(None, 0, "Process 7 exited with status = 1 (0x1)")
        r = o.run_under_lldb("/bin/x", "lldb", _MIN_CONFIG, 6000, None, 300)
        check("run_under_lldb: exit 1 -> fail",
              r.outcome == "fail" and r.returncode == 1)
        o._capture = _fake_capture(
            None, 1, "stopped\n* stop reason = signal SIGSEGV\nbt all ...")
        r = o.run_under_lldb("/bin/x", "lldb", _MIN_CONFIG, 6000, None, 300)
        check("run_under_lldb: a crash -> fail with the signal name",
              r.outcome == "fail" and r.signal == "SIGSEGV")
        # A crash whose dump ALSO contains an exit-status line must still be a crash,
        # not a pass -- the signal check runs first.
        o._capture = _fake_capture(
            None, 1,
            "stop reason = signal SIGABRT\n  Process 1 exited with status = 0")
        r = o.run_under_lldb("/bin/x", "lldb", _MIN_CONFIG, 6000, None, 300)
        check("run_under_lldb: an embedded status in a crash dump is not a pass",
              r.outcome == "fail" and r.signal == "SIGABRT")
        o._capture = _fake_capture(None, 1, "garbage with no markers")
        r = o.run_under_lldb("/bin/x", "lldb", _MIN_CONFIG, 6000, None, 300)
        check("run_under_lldb: no markers -> fail",
              r.outcome == "fail" and r.signal == "crash")
        o._capture = _fake_capture("no_progress", None, "partial")
        r = o.run_under_lldb("/bin/x", "lldb", _MIN_CONFIG, 6000, None, 300)
        check("run_under_lldb: a no-progress kill -> hang (a failure)",
              r.outcome == "hang" and o._is_failure(r.outcome))
        o._capture = _fake_capture("backstop", None, "partial")
        r = o.run_under_lldb("/bin/x", "lldb", _MIN_CONFIG, 6000, None, 300)
        check("run_under_lldb: a backstop kill -> incomplete (NOT a failure)",
              r.outcome == "incomplete" and not o._is_failure(r.outcome))
    finally:
        o._capture = real


def test_rlimit_as_supported():
    # Only Linux honors the RLIMIT_AS preexec cap (macOS raises in preexec,
    # Windows lacks the resource module).
    check("rlimit: on for linux with resource",
          o._rlimit_as_supported("linux", True))
    check("rlimit: off for macOS", not o._rlimit_as_supported("darwin", True))
    check("rlimit: off for windows", not o._rlimit_as_supported("win32", True))
    check("rlimit: off when the resource module is absent",
          not o._rlimit_as_supported("linux", False))


def test_detect_ssl():
    import tempfile
    import shutil
    saved = o.REPO_ROOT
    tmpdir = tempfile.mkdtemp()
    try:
        # Set up a fake build/build_debug/CMakeCache.txt with PONY_SSL_FLAG.
        build_dir = os.path.join(tmpdir, "build", "build_debug")
        os.makedirs(build_dir)
        cache = os.path.join(build_dir, "CMakeCache.txt")
        with open(cache, "w") as f:
            f.write("# Some CMake cache\n")
            f.write("CMAKE_BUILD_TYPE:STRING=Debug\n")
            f.write("PONY_SSL_FLAG:INTERNAL=-Dopenssl_3.0.x\n")
        o.REPO_ROOT = tmpdir
        check("detect_ssl: reads openssl_3.0.x from CMakeCache.txt",
              o.detect_ssl() == "-Dopenssl_3.0.x")

        # LibreSSL flag.
        with open(cache, "w") as f:
            f.write("PONY_SSL_FLAG:INTERNAL=-Dlibressl\n")
        check("detect_ssl: reads libressl from CMakeCache.txt",
              o.detect_ssl() == "-Dlibressl")

        # No cache file → dies.
        shutil.rmtree(os.path.join(tmpdir, "build"))
        try:
            o.detect_ssl()
            check("detect_ssl: dies when no CMakeCache.txt found", False)
        except SystemExit:
            check("detect_ssl: dies when no CMakeCache.txt found", True)

        # Cache file without PONY_SSL_FLAG → dies.
        os.makedirs(build_dir)
        with open(cache, "w") as f:
            f.write("CMAKE_BUILD_TYPE:STRING=Debug\n")
        try:
            o.detect_ssl()
            check("detect_ssl: dies when flag is missing from cache", False)
        except SystemExit:
            check("detect_ssl: dies when flag is missing from cache", True)

        # PONY_SSL_FLAG with an empty value → dies.
        with open(cache, "w") as f:
            f.write("PONY_SSL_FLAG:INTERNAL=\n")
        try:
            o.detect_ssl()
            check("detect_ssl: dies when flag value is empty", False)
        except SystemExit:
            check("detect_ssl: dies when flag value is empty", True)
    finally:
        o.REPO_ROOT = saved
        shutil.rmtree(tmpdir)


def test_parse_netsh_dynamic_ports():
    default_out = (
        "\r\nProtocol tcp Dynamic Port Range\r\n"
        "---------------------------------\r\n"
        "Start Port      : 49152\r\n"
        "Number of Ports : 16384\r\n\r\n"
    )
    wide_out = (
        "Protocol tcp Dynamic Port Range\r\n"
        "Start Port      : 10000\r\n"
        "Number of Ports : 55535\r\n"
    )
    prefixed_out = (
        "Excluded Number of Ports : 10\r\n"
        "Number of Ports : 55535\r\n"
    )
    check("parse_netsh: reads default 16384",
          o._parse_netsh_dynamic_ports(default_out) == 16384)
    check("parse_netsh: reads widened 55535",
          o._parse_netsh_dynamic_ports(wide_out) == 55535)
    check("parse_netsh: ignores prefixed label on earlier line",
          o._parse_netsh_dynamic_ports(prefixed_out) == 55535)
    check("parse_netsh: rejects value split across newline",
          o._parse_netsh_dynamic_ports("Number of Ports :\r\n16384\r\n") is None)
    check("parse_netsh: rejects trailing non-digits",
          o._parse_netsh_dynamic_ports("Number of Ports : 16384abc\r\n") is None)
    check("parse_netsh: rejects zero",
          o._parse_netsh_dynamic_ports("Number of Ports : 0\r\n") is None)
    check("parse_netsh: accepts lower bound 1",
          o._parse_netsh_dynamic_ports("Number of Ports : 1\r\n") == 1)
    check("parse_netsh: accepts upper bound 65535",
          o._parse_netsh_dynamic_ports("Number of Ports : 65535\r\n") == 65535)
    check("parse_netsh: rejects above 65535",
          o._parse_netsh_dynamic_ports("Number of Ports : 65536\r\n") is None)
    check("parse_netsh: None when field missing",
          o._parse_netsh_dynamic_ports("Start Port : 49152\r\n") is None)
    check("parse_netsh: None on empty string",
          o._parse_netsh_dynamic_ports("") is None)


def test_probe_windows_dynamic_ports():
    import subprocess as sp

    class _FakeCompleted:
        def __init__(self, returncode, stdout):
            self.returncode = returncode
            self.stdout = stdout

    def make_runner(responses):
        def fake_run(cmd, **_kwargs):
            family = cmd[2]
            resp = responses[family]
            if isinstance(resp, Exception):
                raise resp
            return resp
        return fake_run

    logs = []
    run_both = make_runner({
        "ipv4": _FakeCompleted(0, b"Number of Ports : 55535\r\n"),
        "ipv6": _FakeCompleted(0, b"Number of Ports : 16384\r\n"),
    })
    check("probe_windows_dynamic_ports: takes min across ipv4 and ipv6",
          o.probe_windows_dynamic_ports(run=run_both, log=logs.append) == 16384
          and len(logs) == 0)

    logs.clear()
    run_bytes = make_runner({
        "ipv4": _FakeCompleted(0, b"\xff\xfe\r\nNumber of Ports : 20000\r\n"),
        "ipv6": _FakeCompleted(0, b"Number of Ports : 55535\r\n"),
    })
    check("probe_windows_dynamic_ports: decodes non-UTF8 bytes",
          o.probe_windows_dynamic_ports(run=run_bytes, log=logs.append) == 20000
          and len(logs) == 0)

    logs.clear()
    run_one_wide = make_runner({
        "ipv4": _FakeCompleted(1, b""),
        "ipv6": _FakeCompleted(0, b"Number of Ports : 55535\r\n"),
    })
    check("probe_windows_dynamic_ports: caps widened surviving family at default on failure",
          o.probe_windows_dynamic_ports(run=run_one_wide, log=logs.append)
          == o.WINDOWS_DEFAULT_DYNAMIC_PORTS
          and len(logs) == 1)

    logs.clear()
    run_one_narrow = make_runner({
        "ipv4": _FakeCompleted(1, b""),
        "ipv6": _FakeCompleted(0, b"Number of Ports : 8000\r\n"),
    })
    check("probe_windows_dynamic_ports: keeps surviving family narrower than default",
          o.probe_windows_dynamic_ports(run=run_one_narrow, log=logs.append) == 8000
          and len(logs) == 1)

    logs.clear()
    run_unparseable_one = make_runner({
        "ipv4": _FakeCompleted(0, b"Anzahl von Ports : 55535\r\n"),
        "ipv6": _FakeCompleted(0, b"Number of Ports : 8000\r\n"),
    })
    check("probe_windows_dynamic_ports: warns on unparseable family and keeps min",
          o.probe_windows_dynamic_ports(run=run_unparseable_one, log=logs.append) == 8000
          and len(logs) == 1)

    logs.clear()
    run_unparseable_both = make_runner({
        "ipv4": _FakeCompleted(0, b"Start Port : 49152\r\n"),
        "ipv6": _FakeCompleted(0, b"Number of Ports : 99999\r\n"),
    })
    check("probe_windows_dynamic_ports: falls back to default when both unparseable",
          o.probe_windows_dynamic_ports(run=run_unparseable_both, log=logs.append)
          == o.WINDOWS_DEFAULT_DYNAMIC_PORTS
          and len(logs) == 3)

    logs.clear()
    run_fail = make_runner({
        "ipv4": OSError("missing netsh"),
        "ipv6": sp.TimeoutExpired(["netsh"], 10),
    })
    check("probe_windows_dynamic_ports: falls back to default when both fail",
          o.probe_windows_dynamic_ports(run=run_fail, log=logs.append)
          == o.WINDOWS_DEFAULT_DYNAMIC_PORTS
          and len(logs) == 3)


def test_windows_port_budget_and_cap():
    check("windows_port_budget: 16384 -> 12288",
          o._windows_port_budget(16384) == 12288)
    check("windows_port_budget: 55535 -> 41651",
          o._windows_port_budget(55535) == 41651)
    check("windows_port_budget: clamps low counts up to MIN_CONNECTIONS",
          o._windows_port_budget(100) == o.MIN_CONNECTIONS)

    check("effective_max_connections: non-Windows preserves None",
          o._effective_max_connections(None, None) is None)
    check("effective_max_connections: non-Windows preserves explicit cap",
          o._effective_max_connections(25000, None) == 25000)
    check("effective_max_connections: Windows caps unset max to budget",
          o._effective_max_connections(None, 12288) == 12288)
    check("effective_max_connections: Windows lowers larger cap to budget",
          o._effective_max_connections(20000, 12288) == 12288)
    check("effective_max_connections: Windows keeps smaller explicit cap",
          o._effective_max_connections(1000, 12288) == 1000)


def test_connections_used():
    cfg = {"workload": {"connections": 1000}}
    clean = o.RunResult(
        "pass", 0, None,
        "RESULT connections=800 spawned=800 completed=800 failed=0 "
        "verified=800 mismatched=0\nPASS\n", "")
    partial = o.RunResult(
        "fail", 1, None,
        "RESULT connections=1000 spawned=900 completed=756 failed=144 "
        "verified=756 mismatched=0\nFAIL\n", "")
    completed_only = o.RunResult(
        "pass", 0, None,
        "RESULT connections=1000 completed=450\n", "")
    zero_result = o.RunResult(
        "fail", 1, None,
        "RESULT connections=1000 spawned=0 completed=0 failed=0 "
        "verified=0 mismatched=0\n", "")
    crashed = o.RunResult("fail", None, "SIGSEGV", "", "")
    check("connections_used: clean RESULT uses spawned/completed over config",
          o._connections_used(cfg, clean) == 800)
    check("connections_used: partial failure uses max(spawned, completed)",
          o._connections_used(cfg, partial) == 900)
    check("connections_used: uses completed when spawned is absent",
          o._connections_used(cfg, completed_only) == 450)
    check("connections_used: zero RESULT counts fall back to configured count",
          o._connections_used(cfg, zero_result) == 1000)
    check("connections_used: missing RESULT falls back to configured count",
          o._connections_used(cfg, crashed) == 1000)


def test_windows_port_budget_pacer():
    for args in ((0, 125.0), (-1, 125.0), (1000, 0.0), (1000, -5.0)):
        try:
            o._WindowsPortBudget(*args)
            check("port_budget: rejects invalid args %r" % (args,), False)
        except ValueError:
            check("port_budget: rejects invalid args %r" % (args,), True)

    def make_pacer(budget, tw=125.0, start=0.0):
        now = [start]
        sleeps = []

        def fake_sleep(dt):
            sleeps.append(dt)
            now[0] += dt

        pacer = o._WindowsPortBudget(
            budget, time_wait_seconds=tw,
            poll=lambda: now[0], sleep=fake_sleep, log=lambda _msg: None)
        return pacer, now, sleeps

    pacer, now, sleeps = make_pacer(1000)
    pacer.record(0)
    check("port_budget: record(0) leaves empty window unblocked",
          pacer.wait_for_capacity(2000) and sleeps == [])

    pacer, now, sleeps = make_pacer(1000)
    pacer.record(600)
    check("port_budget: exact fit does not sleep",
          pacer.wait_for_capacity(400) and sleeps == [])
    pacer.record(-500)
    now[0] = 10.0
    ok = pacer.wait_for_capacity(401)
    check("port_budget: off-by-one sleeps exact wait (negative record ignored)",
          ok and len(sleeps) == 1 and abs(sleeps[0] - 115.0) < 1e-9
          and abs(now[0] - 125.0) < 1e-9)

    logs_evict = []
    now_ev = [0.0]
    sleeps_ev = []
    pacer = o._WindowsPortBudget(
        1000, time_wait_seconds=125.0,
        poll=lambda: now_ev[0],
        sleep=lambda dt: (sleeps_ev.append(dt), now_ev.__setitem__(0, now_ev[0] + dt)),
        log=logs_evict.append)
    pacer.record(1000)
    now_ev[0] = 125.0
    check("port_budget: entry at exact expiry evicted without sleep or log",
          pacer.wait_for_capacity(1000, deadline=125.0)
          and sleeps_ev == [] and logs_evict == [])

    # Float64 boundary: (3.651 + 124.99) - 3.641 == 124.99999999999999 < 125.0,
    # so elapsed-time eviction would spin; expiry-timestamp eviction finishes in
    # one sleep and frees the budget for follow-up calls.
    pacer, now, sleeps = make_pacer(1000, tw=125.0, start=3.641)
    pacer.record(1000)
    now[0] = 3.651
    ok1 = pacer.wait_for_capacity(100)
    pacer.record(100)
    ok2 = pacer.wait_for_capacity(900, deadline=now[0])
    check("port_budget: float64 boundary evicts in one sleep without spin",
          ok1 and ok2 and len(sleeps) == 1 and now[0] >= 3.641 + 125.0)

    pacer, now, sleeps = make_pacer(1000, tw=100.0, start=0.0)
    pacer.record(300)  # expires at 100
    now[0] = 20.0
    pacer.record(400)  # expires at 120
    now[0] = 40.0
    pacer.record(300)  # expires at 140 (in_window=1000)
    now[0] = 50.0
    # Need 600 -> must free at least 600 -> both 300 (100) and 400 (120) must expire.
    ok = pacer.wait_for_capacity(600)
    check("port_budget: multi-entry eviction sleeps once to target expiry",
          ok and len(sleeps) == 1 and abs(sleeps[0] - 70.0) < 1e-9
          and abs(now[0] - 120.0) < 1e-9)
    # Only (140, 300) should remain at t=120: 700 fits immediately, 701 waits to 140.
    check("port_budget: multi-entry eviction removes all expired entries",
          pacer.wait_for_capacity(700, deadline=120.0) and len(sleeps) == 1)
    check("port_budget: multi-entry eviction keeps unexpired entries",
          pacer.wait_for_capacity(701) and len(sleeps) == 2
          and abs(sleeps[1] - 20.0) < 1e-9 and abs(now[0] - 140.0) < 1e-9)

    pacer, now, sleeps = make_pacer(1000, tw=100.0, start=0.0)
    pacer.record(300)  # expires at 100
    now[0] = 20.0
    pacer.record(400)  # expires at 120
    now[0] = 40.0
    pacer.record(300)  # expires at 140
    now[0] = 120.0
    check("port_budget: single _evict pass clears multiple expired entries",
          pacer.wait_for_capacity(700, deadline=120.0) and sleeps == [])

    pacer, now, sleeps = make_pacer(10000, tw=100.0, start=35.0)
    pacer.record(4000)  # expires at 135
    now[0] = 75.0
    pacer.record(6000)  # expires at 175
    now[0] = 80.0
    # Need 5000 -> entry 0 (135) frees 4000 (not enough), entry 1 (175) >= deadline 160.
    ok = pacer.wait_for_capacity(5000, deadline=160.0)
    check("port_budget: multi-entry deadline returns False with zero sleep",
          (not ok) and sleeps == [] and now[0] == 80.0)

    pacer, now, sleeps = make_pacer(1000, tw=100.0, start=0.0)
    pacer.record(1000)  # expires at 100
    now[0] = 50.0
    check("port_budget: target_expires == deadline returns False without sleep",
          (not pacer.wait_for_capacity(1, deadline=100.0)) and sleeps == [])
    check("port_budget: target_expires < deadline sleeps and returns True",
          pacer.wait_for_capacity(1, deadline=101.0)
          and len(sleeps) == 1 and abs(now[0] - 100.0) < 1e-9)

    now_e = [10.0]
    sleeps_e = []

    def early_sleep(dt):
        sleeps_e.append(dt)
        now_e[0] += dt / 2.0 if len(sleeps_e) == 1 else dt

    pacer_e = o._WindowsPortBudget(
        1000, time_wait_seconds=100.0,
        poll=lambda: now_e[0], sleep=early_sleep, log=lambda _msg: None)
    pacer_e.record(1000)  # expires at 110
    now_e[0] = 20.0
    ok = pacer_e.wait_for_capacity(100)
    check("port_budget: early wakeup retries until expiry",
          ok and len(sleeps_e) == 2 and abs(now_e[0] - 110.0) < 1e-9)

    pacer, now, sleeps = make_pacer(1000, tw=100.0, start=0.0)
    check("port_budget: needed > budget on empty window returns True",
          pacer.wait_for_capacity(2000) and sleeps == [])
    pacer.record(500)  # expires at 100
    now[0] = 10.0
    pacer.record(400)  # expires at 110
    now[0] = 20.0
    ok = pacer.wait_for_capacity(2000)
    check("port_budget: needed > budget drains full window without hang",
          ok and len(sleeps) == 1 and abs(now[0] - 110.0) < 1e-9)


def main():
    for fn in (test_resolve_config_deterministic, test_clamp_run,
               test_memory_budget, test_memory_budget_trims,
               test_est_peak_bytes_monotonic,
               test_memory_budget_rotates_the_trimmed_lever,
               test_max_connections_cap, test_macos_draw_from_own_sets,
               test_resolve_config_coverage_and_invariants,
               test_ponymaxthreads_is_last_and_host_dependent,
               test_resolve_seeds, test_validate_args,
               test_build_argv, test_parse_result, test_lldb_argv,
               test_lldb_exit_code, test_watchdog_kill_reason,
               test_parse_done, test_is_progress, test_classify_outcome,
               test_is_failure, test_watch_for_progress, test_run_once,
               test_run_under_lldb, test_rlimit_as_supported,
               test_detect_ssl, test_parse_netsh_dynamic_ports,
               test_probe_windows_dynamic_ports,
               test_windows_port_budget_and_cap, test_connections_used,
               test_windows_port_budget_pacer):
        fn()
    if FAILURES:
        print("\n%d failure(s): %s" % (len(FAILURES), ", ".join(FAILURES)))
        return 1
    print("\nall orchestrate_tcp_test checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
