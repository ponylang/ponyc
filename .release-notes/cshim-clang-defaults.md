## Compile C shims with more of the platform's defaults

When `ponyc` compiled the C files in a package, it left out some options that the `clang` command uses. It now uses these:

- **All platforms:** release builds use vector instructions for loops where they can, which makes many loops over arrays faster.
- **All platforms:** if the CPU you build for has an instruction for it, C code can compute `a * b + c` in one step. 64-bit Arm CPUs and most recent x86-64 CPUs have one. `ponyc` builds for your computer's CPU unless you use `--cpu` or `--triple`. The instruction is faster and rounds once instead of twice, so the last digit of a floating-point result can change. To turn this off in a C file, add `#pragma STDC FP_CONTRACT OFF`.
- **macOS:** C code no longer assumes that memory is aligned to more than 16 bytes, unless a type has its own `aligned` attribute. `malloc` doesn't guarantee more.
- **OpenBSD:** C code can use a thread-local variable from a library that the system's compiler built. Before, the program didn't link.
