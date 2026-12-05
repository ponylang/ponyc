"""
Mid-behavior GC benchmark: loop timings.

`tight` times a loop of `n` iterations that updates four accumulators, each
from its own value and the loop counter. `control` times the same loop with one
more comparison, of the loop counter against a value that `Main` sends, and a
push onto an array when the two are equal, which never happens. The push can
allocate, and nothing in `tight`'s loop can. Compare `tight` with `control` in
one build.

`tight-due` is `tight` with a call to `pony_triggergc` just before the loop, so
a collection is due on entry to the loop. In a build that gives the loop a copy
without its poll, a test on entry to the loop selects the copy only when no
collection is due. So `tight-due`'s loop polls on every iteration, even after
its first poll collects. Compare `tight-due` with `tight` in one build.

`recursive` times a loop of `n` iterations. Each iteration calls `rec(i % 8,
8)`, which runs a loop of 8 iterations and then calls itself with its first
argument less one until that argument is 0. So each iteration of the outer loop
runs 1 to 8 calls of `rec` and allocates one box for the result.

`short` times a loop of `n` iterations, each of which runs an inner loop of `k`
iterations. `short-dno` is `short` with a call to `DoNotOptimise` in the inner
loop. Neither allocates in its loops. A loop that calls `DoNotOptimise` gets no
copy without its poll, so `short-dno` is a control: its inner loop polls on
every iteration in any build. `short-push` is `short` with one more comparison
in the outer loop, of the loop counter against a value that `Main` sends, and a
push onto an array when the two are equal, which never happens.

`tight-noroot` and `short-noroot` are `tight` and `short` without the array
that the other modes keep live across their loops. No pointer is live across
their loops, so their polls have no roots.

Compare the time of `recursive`, and of `short`, `short-dno`, `short-push` and
`short-noroot` at `k` = 0, 1, 2 and 3, between two ponyc builds, such as a
build before and a build after a change to the compiler or the runtime. Compare
`tight`, `tight-due` and `tight-noroot` the same way. Compare instruction
counts as well as times, for example with `perf stat`. Main reads the clock,
calls the worker actor's behavior for the mode, which runs only the loop, and
reads the clock again when the worker replies. The program prints the time from
the call to the reply as `ns=...`.

Positional args: mode [n [k]]. `mode` is `control`, `recursive`, `short`,
`short-dno`, `short-noroot`, `short-push`, `tight`, `tight-due` or
`tight-noroot`. `n` defaults to 10000000 for `recursive` and to 100000000 for
the other modes. `k` is the inner loop's iteration count for `short`,
`short-dno`, `short-noroot` and `short-push`, and defaults to 1; the other
modes ignore it. A missing or unknown mode, or a non-numeric `n` or `k`, is
rejected.
"""
use "time"

use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

class _Walker
  // Returning a USize as `(USize | None)` allocates a box.
  fun \noinline\ ref rec(n: USize, k: USize): (USize | None) =>
    var t: USize = n
    var j: USize = 0
    while j < k do
      t = t + (j xor (t >> 3))
      j = j + 1
    end
    if n == 0 then t else rec(n - 1, k) end

// Main parses the arguments and reads the clock, not the worker, because some
// of those calls turn off the calling actor's mid-behavior collections.
actor Worker
  let _main: Main

  new create(main: Main) =>
    _main = main

  be recursive(n: USize) =>
    let keep = Array[String]
    keep.push("x")
    let w = _Walker
    var total: USize = 0
    var i: USize = 0
    while i < n do
      match w.rec(i % 8, 8)
      | let u: USize => total = total + u
      end
      i = i + 1
    end
    _main.done("recursive", "total", total.u64(), keep.size())

  be control(n: USize, never: USize) =>
    let keep = Array[String]
    keep.push("x")
    var a: U64 = 0
    var b: U64 = 0
    var c: U64 = 0
    var d: U64 = 0
    var i: USize = 0
    while i < n do
      if i == never then keep.push("y") end
      let x = i.u64()
      a = a.rotl(1) xor x
      b = b.rotl(3) xor x
      c = c.rotl(5) + x
      d = d.rotl(7) + x
      i = i + 1
    end
    _main.done("control", "s", a xor b xor c xor d, keep.size())

  be tight(n: USize) =>
    let keep = Array[String]
    keep.push("x")
    var a: U64 = 0
    var b: U64 = 0
    var c: U64 = 0
    var d: U64 = 0
    var i: USize = 0
    while i < n do
      let x = i.u64()
      a = a.rotl(1) xor x
      b = b.rotl(3) xor x
      c = c.rotl(5) + x
      d = d.rotl(7) + x
      i = i + 1
    end
    _main.done("tight", "s", a xor b xor c xor d, keep.size())

  be tight_due(n: USize) =>
    let keep = Array[String]
    keep.push("x")
    var a: U64 = 0
    var b: U64 = 0
    var c: U64 = 0
    var d: U64 = 0
    @pony_triggergc(@pony_ctx())
    var i: USize = 0
    while i < n do
      let x = i.u64()
      a = a.rotl(1) xor x
      b = b.rotl(3) xor x
      c = c.rotl(5) + x
      d = d.rotl(7) + x
      i = i + 1
    end
    _main.done("tight-due", "s", a xor b xor c xor d, keep.size())

  be tight_noroot(n: USize) =>
    var a: U64 = 0
    var b: U64 = 0
    var c: U64 = 0
    var d: U64 = 0
    var i: USize = 0
    while i < n do
      let x = i.u64()
      a = a.rotl(1) xor x
      b = b.rotl(3) xor x
      c = c.rotl(5) + x
      d = d.rotl(7) + x
      i = i + 1
    end
    _main.done("tight-noroot", "s", a xor b xor c xor d, 0)

  be short(n: USize, k: USize) =>
    let keep = Array[String]
    keep.push("x")
    var s: U64 = 0
    var i: USize = 0
    while i < n do
      var j: USize = 0
      while j < k do
        s = s + (j.u64() xor (s >> 3))
        j = j + 1
      end
      s = s + 1
      i = i + 1
    end
    _main.done("short", "s", s, keep.size())

  be short_noroot(n: USize, k: USize) =>
    var s: U64 = 0
    var i: USize = 0
    while i < n do
      var j: USize = 0
      while j < k do
        s = s + (j.u64() xor (s >> 3))
        j = j + 1
      end
      s = s + 1
      i = i + 1
    end
    _main.done("short-noroot", "s", s, 0)

  be short_dno(n: USize, k: USize) =>
    let keep = Array[String]
    keep.push("x")
    var s: U64 = 0
    var i: USize = 0
    while i < n do
      var j: USize = 0
      while j < k do
        s = s + (j.u64() xor (s >> 3))
        DoNotOptimise[U64](s)
        j = j + 1
      end
      s = s + 1
      i = i + 1
    end
    _main.done("short-dno", "s", s, keep.size())

  be short_push(n: USize, k: USize, never: USize) =>
    let keep = Array[String]
    keep.push("x")
    var s: U64 = 0
    var i: USize = 0
    while i < n do
      if i == never then keep.push("y") end
      var j: USize = 0
      while j < k do
        s = s + (j.u64() xor (s >> 3))
        j = j + 1
      end
      s = s + 1
      i = i + 1
    end
    _main.done("short-push", "s", s, keep.size())

actor Main
  let _env: Env
  var _start: U64 = 0

  new create(env: Env) =>
    _env = env
    try
      let mode = env.args(1)?
      let default: USize =
        if mode == "recursive" then 10_000_000 else 100_000_000 end
      let n = _arg(env, 2, default)?
      let k = _arg(env, 3, 1)?
      let never = USize.max_value()
      match mode
      | "control" => _start_clock(Worker(this)).control(n, never)
      | "recursive" => _start_clock(Worker(this)).recursive(n)
      | "short" => _start_clock(Worker(this)).short(n, k)
      | "short-dno" => _start_clock(Worker(this)).short_dno(n, k)
      | "short-noroot" => _start_clock(Worker(this)).short_noroot(n, k)
      | "short-push" => _start_clock(Worker(this)).short_push(n, k, never)
      | "tight" => _start_clock(Worker(this)).tight(n)
      | "tight-due" => _start_clock(Worker(this)).tight_due(n)
      | "tight-noroot" => _start_clock(Worker(this)).tight_noroot(n)
      else error
      end
    else
      env.err.print("usage: poll-cost "
        + "control|recursive|short|short-dno|short-noroot|short-push|tight|"
        + "tight-due|tight-noroot [n [k]] -- n and k are non-negative integers")
      env.exitcode(1)
    end

  fun ref _start_clock(worker: Worker): Worker =>
    _start = Time.nanos()
    worker

  be done(mode: String, name: String, result: U64, kept: USize) =>
    let ns = Time.nanos() - _start
    _env.out.print("poll-cost " + mode + " ns=" + ns.string() + " " + name
      + "=" + result.string() + " keep=" + kept.string())

  fun _arg(env: Env, i: USize, default: USize): USize ? =>
    if env.args.size() > i then env.args(i)?.usize()? else default end
