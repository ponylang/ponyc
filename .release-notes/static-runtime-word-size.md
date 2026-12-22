## Fix linking a runtime for the wrong word size on Linux

When `ponyc` links a static Pony runtime on Linux, it skips directories with startup objects (`crtbeginS.o` or `crtbeginT.o`) for another architecture. It didn't look at whether the objects are 32-bit or 64-bit. So for a `riscv64` target, it could take a directory for `riscv32`, and for an x86-64 target, it could take one for the x32 ABI.

The link then failed with an error from the linker about incompatible files, even if a directory with the right runtime came later. `ponyc` now skips the wrong directory and uses the right one. If there is none, you get an error that names the directories it skipped. It checks the C library's startup objects in the sysroot the same way.
