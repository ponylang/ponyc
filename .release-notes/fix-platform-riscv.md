## Fix `Platform.riscv()` and `ifdef riscv`

`Platform.riscv()` failed to compile with "unimplemented compile intrinsic", and `ifdef riscv` was rejected with `"riscv" is not a valid platform flag`, on every target. Both now work: they are true when compiling for a RISC-V target and false otherwise, like `Platform.x86()` and `Platform.arm()`.

Because `riscv` is now a platform flag, it can no longer be used as a user build flag, as `x86` and `arm` already cannot: `ifdef "riscv"` now fails with `"riscv" is not a valid user build flag`.
