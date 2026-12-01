## Check `\noalloc\` methods in default release builds

The compiler checks that a `\noalloc\` method doesn't allocate heap memory, either directly or through the functions it calls. The documentation says that this check runs in release builds. Before this fix, the check ran only in release builds made with `--thin-lto`. The default release build, `ponyc` with neither `-d` nor `--thin-lto`, linked a `\noalloc\` method that allocates and gave no error.

For example, a default release build of this program compiled, linked, and printed `3`:

```pony
actor Main
  new create(env: Env) =>
    env.out.print(_make(3).size().string())

  fun \noalloc\ _make(n: USize): Array[U8] =>
    Array[U8].init(0, n)
```

Now every release build runs the check. A default release build of this program fails to link with these errors:

```
function 'Main_box__make_Zo' is marked \noalloc\ but performs a heap allocation
function 'Main_ref__make_Zo' is marked \noalloc\ but performs a heap allocation
function 'Main_val__make_Zo' is marked \noalloc\ but performs a heap allocation
```

Debug builds (`-d`) still don't run the check.

This fix can stop a program that compiles today from compiling in a default release build. That happens when a `\noalloc\` method allocates or reaches an FFI call. An FFI call that doesn't allocate also fails the check. For example, `==` on `String` calls `memcmp`, and the compiler generates a call to `memcmp` for `is` on boxed values. The error for these says `performs an FFI call`. These programs already failed to compile with `--thin-lto`.

The calls that the check accepts depend on how your ponyc was built. Some builds of ponyc don't have runtime bitcode: ponyc built with MSVC on Windows, ponyc built with gcc, and ponyc built with clang and `PONY_RUNTIME_BITCODE=OFF`. With a ponyc build without runtime bitcode, a method such as `String.hash()`, which makes an FFI call into the Pony runtime, fails the check as an FFI call. With a ponyc build with runtime bitcode, the check follows that call into the runtime and accepts `String.hash()`.

With a ponyc build without runtime bitcode, the check can miss a `\noalloc\` method that the compiler inlines into every caller, for example a method on a primitive or a struct, or a behaviour. Such a method links even if it allocates. This is not new: `--thin-lto` already behaved this way. With a ponyc build with runtime bitcode, the check covers these methods, except in programs linked with `--static`, where the check can miss them in the same way.

This fix also corrects two wrong errors from ponyc builds without runtime bitcode. These builds rejected a `\noalloc\` method as an FFI call when the compiler moved its allocation to the stack, when the method stored a pointer (for example into an `Array[String]` element or a struct field), or when the method converted a pointer to an integer with `Pointer.usize()`. These builds also reported a method that did allocate as an FFI call instead of a heap allocation. Before this fix, these wrong errors appeared only with `--thin-lto`.
