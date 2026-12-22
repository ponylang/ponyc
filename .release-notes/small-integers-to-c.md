## Fix wrong values passed to C for small integers

A C function could get a wrong number for an argument of type `Bool`, `U8`, `I8`, `U16` or `I16`. In this example, `n.u16()` is 65535, but C could get 131071:

```pony
use @send_port[None](port: U16)

actor Main
  new create(env: Env) =>
    let n = env.args.size().u32() + 0x1FFFE
    @send_port(n.u16())
```

It depended on the platform, the C compiler and how the C code was optimized. On x86-64 Linux, it happened with optimized C code that Clang compiled. That includes the C files in a package that `ponyc` compiles for you, unless you use `--debug`. A call through a C function pointer had the same problem.

An argument after `...`, as in a call to `printf`, could be wrong with any C compiler, also with `--debug`. For example, C could get 255 for an `I8` of -1.

In the other direction, C could get a wrong number from a Pony function that returns one of these types, on RISC-V, 32-bit Arm and macOS on Arm. This was for the methods of `\c_api\` types, bare functions, bare lambdas, and methods that you pass with `addressof`. A `Bool` result could also be wrong on x86, with any C compiler. On 64-bit RISC-V, it also happened with `I32` and `U32`, for these results and for the arguments of a call through a C function pointer.
