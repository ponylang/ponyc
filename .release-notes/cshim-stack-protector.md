## Compile C shims with a stack protector on macOS and OpenBSD

`ponyc` now compiles the C files in a package with a stack protector on macOS and OpenBSD, as `clang` does on those systems. The compiler puts a check value after the arrays on a function's stack. If C code writes past the end of an array and changes that value, the program stops when the function returns. Before, it could continue with overwritten memory.

Correct C code does the same as before. Functions that have the check run a few more instructions. On macOS, arrays smaller than 8 bytes and some arrays in structs aren't checked.
