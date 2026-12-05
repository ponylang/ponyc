"""
Mid-behavior GC benchmark: garbage dropped before loops in which nothing can
allocate.

A worker actor runs up to eight steps and then allocates and fills one more
array of `size` bytes. Each step allocates and fills an array of `size` bytes,
drops it, and runs a loop of `length` iterations in which nothing can allocate.
A `length` of 0 runs no iteration. Main reads the clock, calls the worker
actor's behavior for the mode, and reads the clock again when the worker
replies. The program prints the time from the call to the reply as `ns=...`.

The mode sets where the steps are. `top-level` runs each step as a call to a
method, one after another in the behavior. `outer-loop` writes the code of each
step out in the body of a `while` loop. The loop's iteration count, 1, is an
argument of the behavior that Main calls, so the loop runs once. After step
`steps`, a `break` leaves the loop, except after step 8, the last step in the
body.

Compare peak resident memory, read from outside (for example with
`/usr/bin/time -v`), for a run with a `length` above 0 and a run with the same
mode, `steps` and `size` and a `length` of 0. When a collection frees each
dropped array before the next allocation, the peak stays near one array. When
no collection runs during the behavior, the peak is near `steps` + 1 arrays.

Positional args: mode [steps [size [length]]]. `mode` is `outer-loop` or
`top-level`. `steps` is 1 to 8 (default 6), `size` is in bytes (default
128000000), and `length` is the loop's iteration count (default 50000000). A
missing or unknown mode, a non-numeric argument, or a step count outside 1 to 8
is rejected rather than run at the default.
"""
use "time"

class _Step
  let _size: USize
  let _length: USize

  new create(size: USize, length: USize) =>
    _size = size
    _length = length

  fun ref step(seed: U8): USize =>
    var garbage = Array[U8].init(seed, _size)
    DoNotOptimise[Array[U8]](garbage)
    var s = garbage.size()
    garbage = Array[U8]
    var i: USize = 0
    while i < _length do
      s = s + (i xor (s >> 3))
      i = i + 1
    end
    s

// Main parses the arguments and reads the clock, not the worker, because some
// of those calls turn off the calling actor's mid-behavior collections.
actor Worker
  let _main: Main

  new create(main: Main) =>
    _main = main

  be top_level(steps: USize, size: USize, length: USize) =>
    let step = _Step(size, length)
    var s1: USize = 0
    var s2: USize = 0
    var s3: USize = 0
    var s4: USize = 0
    var s5: USize = 0
    var s6: USize = 0
    var s7: USize = 0
    var s8: USize = 0
    if steps >= 1 then s1 = step.step(1) end
    if steps >= 2 then s2 = step.step(2) end
    if steps >= 3 then s3 = step.step(3) end
    if steps >= 4 then s4 = step.step(4) end
    if steps >= 5 then s5 = step.step(5) end
    if steps >= 6 then s6 = step.step(6) end
    if steps >= 7 then s7 = step.step(7) end
    if steps >= 8 then s8 = step.step(8) end
    let s = s1 + s2 + s3 + s4 + s5 + s6 + s7 + s8
    let last = Array[U8].init(9, size)
    DoNotOptimise[Array[U8]](last)
    _main.done("top-level", steps, s, last.size())

  be outer_loop(steps: USize, size: USize, length: USize, rounds: USize) =>
    var s: USize = 0
    var round: USize = 0
    while round < rounds do
      var garbage = Array[U8].init(1, size)
      DoNotOptimise[Array[U8]](garbage)
      s = s + garbage.size()
      garbage = Array[U8]
      var i: USize = 0
      while i < length do
        s = s + (i xor (s >> 3))
        i = i + 1
      end
      if steps < 2 then break end
      garbage = Array[U8].init(2, size)
      DoNotOptimise[Array[U8]](garbage)
      s = s + garbage.size()
      garbage = Array[U8]
      i = 0
      while i < length do
        s = s + (i xor (s >> 3))
        i = i + 1
      end
      if steps < 3 then break end
      garbage = Array[U8].init(3, size)
      DoNotOptimise[Array[U8]](garbage)
      s = s + garbage.size()
      garbage = Array[U8]
      i = 0
      while i < length do
        s = s + (i xor (s >> 3))
        i = i + 1
      end
      if steps < 4 then break end
      garbage = Array[U8].init(4, size)
      DoNotOptimise[Array[U8]](garbage)
      s = s + garbage.size()
      garbage = Array[U8]
      i = 0
      while i < length do
        s = s + (i xor (s >> 3))
        i = i + 1
      end
      if steps < 5 then break end
      garbage = Array[U8].init(5, size)
      DoNotOptimise[Array[U8]](garbage)
      s = s + garbage.size()
      garbage = Array[U8]
      i = 0
      while i < length do
        s = s + (i xor (s >> 3))
        i = i + 1
      end
      if steps < 6 then break end
      garbage = Array[U8].init(6, size)
      DoNotOptimise[Array[U8]](garbage)
      s = s + garbage.size()
      garbage = Array[U8]
      i = 0
      while i < length do
        s = s + (i xor (s >> 3))
        i = i + 1
      end
      if steps < 7 then break end
      garbage = Array[U8].init(7, size)
      DoNotOptimise[Array[U8]](garbage)
      s = s + garbage.size()
      garbage = Array[U8]
      i = 0
      while i < length do
        s = s + (i xor (s >> 3))
        i = i + 1
      end
      if steps < 8 then break end
      garbage = Array[U8].init(8, size)
      DoNotOptimise[Array[U8]](garbage)
      s = s + garbage.size()
      garbage = Array[U8]
      i = 0
      while i < length do
        s = s + (i xor (s >> 3))
        i = i + 1
      end
      round = round + 1
    end
    let last = Array[U8].init(9, size)
    DoNotOptimise[Array[U8]](last)
    _main.done("outer-loop", steps, s, last.size())

actor Main
  let _env: Env
  var _start: U64 = 0

  new create(env: Env) =>
    _env = env
    try
      let mode = env.args(1)?
      let steps = _arg(env, 2, 6)?
      if (steps < 1) or (steps > 8) then error end
      let size = _arg(env, 3, 128_000_000)?
      let length = _arg(env, 4, 50_000_000)?
      match mode
      | "outer-loop" => _start_clock(Worker(this)).outer_loop(steps, size,
        length, 1)
      | "top-level" => _start_clock(Worker(this)).top_level(steps, size, length)
      else
        error
      end
    else
      env.err.print("usage: loop-garbage outer-loop|top-level "
        + "[steps [size [length]]] -- steps is 1 to 8, and each other argument "
        + "is a non-negative integer")
      env.exitcode(1)
    end

  fun ref _start_clock(worker: Worker): Worker =>
    _start = Time.nanos()
    worker

  be done(mode: String, steps: USize, s: USize, last: USize) =>
    let ns = Time.nanos() - _start
    _env.out.print("loop-garbage " + mode + " ns=" + ns.string() + " steps="
      + steps.string() + " s=" + s.string() + " last=" + last.string())

  fun _arg(env: Env, i: USize, default: USize): USize ? =>
    if env.args.size() > i then env.args(i)?.usize()? else default end
