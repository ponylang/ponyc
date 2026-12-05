# Mid-behavior GC benchmarks

Standalone Pony programs that measure the time and the peak memory of loops in a behavior, when the actor can collect garbage before the behavior ends. These are ordinary Pony programs, not Google Benchmark suites.

## Programs

- `loop-garbage/` -- Measures the peak memory of a behavior that drops garbage before loops in which nothing can allocate. The program's docstring describes the modes and the arguments, and says which runs to compare.
- `poll-cost/` -- Times loops that poll. The modes differ in what the loop does, in whether a pointer is live across the loop, and in whether a collection is due on entry to the loop. The program's docstring describes the modes and the arguments, and says which runs to compare. In an optimized build, a loop that polls can run a copy without its poll when no collection is due on entry to the loop. A loop entered when a collection is due runs with its poll on every iteration, so `tight-due` gets no speedup.

In each program, `Main` parses the arguments and reads the clock, and a worker actor runs only the measured code and replies to `Main`. Some of the calls that `Main` makes, such as `String.usize`, turn off the calling actor's mid-behavior collections for the rest of its life. Each program prints the time from the call of the worker's behavior to the reply as `ns=...`.

## Building and running

Build with a ponyc from the `release` preset. A ponyc from the `debug` preset links a runtime that keeps its asserts, and its programs keep each poll in a loop on every iteration, even in an optimized build. Measure an optimized build, the default, not a debug build (`-d`).

```bash
./build/release/ponyc benchmarks/micro/midbehavior-gc/loop-garbage -o /tmp/bin -b loop-garbage
./build/release/ponyc benchmarks/micro/midbehavior-gc/poll-cost -o /tmp/bin -b poll-cost
```

Each program keeps one actor busy, so run it with one scheduler thread:

```bash
/usr/bin/time -v /tmp/bin/loop-garbage top-level 6 128000000 50000000 --ponymaxthreads 1 --ponynoscale
/usr/bin/time -v /tmp/bin/loop-garbage outer-loop 6 128000000 50000000 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost tight 100000000 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost tight-due 100000000 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost tight-noroot 100000000 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost control 100000000 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost recursive 10000000 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost short 100000000 1 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost short-dno 100000000 1 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost short-push 100000000 1 --ponymaxthreads 1 --ponynoscale
/tmp/bin/poll-cost short-noroot 100000000 1 --ponymaxthreads 1 --ponynoscale
```

Peak resident memory is read from outside with `/usr/bin/time -v` (the "Maximum resident set size" line). Build with `--thin-lto` to measure a ThinLTO build as well as the default full LTO build.
