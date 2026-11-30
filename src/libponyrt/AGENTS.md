# Runtime FFI functions on Windows

Define new `PONY_API` functions that Pony calls through FFI between `PONY_EXTERN_C_BEGIN` and `PONY_EXTERN_C_END`, as in [lang/stat.c](lang/stat.c). The MSVC build compiles the runtime's `.c` files as C++. `PONY_API` exports the function. The linkage macros give it the C name that Pony uses at link time. A Linux build compiles these files as C, so it can succeed even if the Windows build produces a C++-mangled name.

To check a symbol after an x64 Windows debug build, run this command from the repository root in an x64 Native Tools Command Prompt. Replace `pony_os_stat` with the function name. The `External` definition should show that exact name after the vertical bar.

```bat
dumpbin /SYMBOLS build\debug\libponyrt.lib | findstr pony_os_stat
```
