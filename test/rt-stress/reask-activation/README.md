# Re-ask activation check

Checks that work spreads past a busy scheduler thread after the threads it asked for help found nothing to do.

A scheduler thread that has two runnable actors sends `SCHED_ACTIVATE` to a passive thread. If that thread wakes and finds nothing to steal, it goes passive again. The asking thread marks each thread it has asked. A runtime that never asks a marked thread again leaves every passive thread marked after a run that starts with many such requests, and later parallel work runs on one thread. This program checks for that.

## Phases

A timer that never fires keeps the ASIO thread noisy for the whole run, so scheduler 0 can stay passive.

1. **Asking**: one always-runnable actor (`Busy`) and a 20 ms timer whose notify sends to a second actor. Each fire makes `Blip` runnable next to `Busy` for a moment, so the busy thread asks a passive thread for help, and that thread finds nothing to do. This lasts 2 seconds.
2. **Settling**: the 20 ms timer is cancelled. The Timers ASIO event, still set for the cancelled timer's next fire, fires once more; the program lets 200 ms pass.
3. **On scheduler 0**: `Busy` waits, for up to 3 seconds, until it runs on scheduler 0 while every other scheduler is passive. A passive scheduler 0 wakes itself for the cycle detector and would steal the work without being asked, so the check is meaningful only from this state.
4. **Spreading**: `Busy` starts four `Spinner` actors per scheduler thread. The check passes when a `Spinner` runs on a scheduler other than 0 within 2 seconds.

The runtime still puts the cycle detector on the inject queue during phase 4. A passive thread that pops it there takes work without being asked, so a runtime that never asks a marked thread again can still pass now and then.

To check that the program still finds the bug after a scheduler change, make the reschedule site in `run()` (`src/libponyrt/sched/scheduler.c`) call `sched_maybe_activate(sched, false)`, so it never asks a marked thread again. At two schedulers, the program then prints FAILED in about 19 runs of 20.

## Running

From the repository root:

    build/release/ponyc test/rt-stress/reask-activation -o build/release
    build/release/reask-activation

To check with two scheduler threads on Linux, restrict the program to two cores, for example `taskset -c 0,2 build/release/reask-activation`.

## Results

The last line of output is one of:

- `PASSED: ...` (exit 0): a spinner ran on another scheduler; the line gives the delay.
- `FAILED: ...` (exit 1): every spinner ran on scheduler 0 for 2 seconds.
- `SKIPPED: ...` (exit 0): the program had one scheduler thread, or `Busy` never ran on scheduler 0 with every other scheduler passive, so the check couldn't run.
