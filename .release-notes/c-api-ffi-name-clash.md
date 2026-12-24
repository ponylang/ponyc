## Report an error when a C function has the same name as a `\c_api\` method

In C, the method `f` of a `\c_api\` type `Lib` in your program's package is `Lib_f`. If a package in the program also declared a C function with that name, with `use @`, `ponyc` didn't report it. C code that called the method could get the C function instead, a package that called the C function could get the method instead, or the program didn't link.

It's now an error to have both. It's an error whichever package has the `use @`, even if nothing calls the C function or the `use @` has a condition like `if windows`. So this also rejects some programs that worked.

Before, if this program linked a C library that has `SSL_pending`, C code that called `SSL_pending` to run the method ran the library's function instead:

```pony
use @SSL_pending[I32](ssl: Pointer[None])

primitive \c_api\ SSL
  fun pending(x: I64): I64 => x + 1

actor Main
  new create(env: Env) =>
    env.out.print(@SSL_pending(Pointer[None]).string())
```

Give the type another name in C. A type alias does that without changing any Pony code that uses the type. C code then calls `Connection_pending`:

```pony
use @SSL_pending[I32](ssl: Pointer[None])

type \c_api\ Connection is SSL

primitive SSL
  fun pending(x: I64): I64 => x + 1

actor Main
  new create(env: Env) =>
    env.out.print(@SSL_pending(Pointer[None]).string())
```

You can get this error for a C function that you don't use yourself. The `net` package declares `ERR_get_error`, for example, so a program that uses `net` can't have a `\c_api\` type `ERR` with a method `get_error`.

If you write a library, you can get it when you build the library as a program, such as to run its tests, even though programs that use the library compile. A `use @Lib_f` only clashes with a `\c_api\` type `Lib` in the program's own package.

A package could also declare one of the program's methods with `use @` and call it through C. That's an error too. Call the method from Pony instead. Here, `Lib` is in the program's package, in the directory `program`, and `Caller` is in another package.

Before:

```pony
use @Lib_f[I64](x: I64)

primitive Caller
  fun apply(): I64 => @Lib_f(1)
```

After:

```pony
use "../program"

primitive Caller
  fun apply(): I64 => Lib.f(1)
```
