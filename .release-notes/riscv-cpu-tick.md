## Fix RISC-V programs that never exit

On 64-bit RISC-V, a program that was compiled without `--debug` could keep all of its scheduler threads busy when it had nothing left to do, and never exit. It happened when `ponyc` found the runtime's bitcode, `libponyrt.bc`, for RISC-V. Programs now exit when they're done, and threads with no work go to sleep.

The runtime also no longer reads the CPU's cycle counter on RISC-V. Current Linux kernels treat that as an illegal instruction unless the `kernel.perf_user_access` setting is 2, so a program could crash.
