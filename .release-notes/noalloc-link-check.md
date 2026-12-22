## Fix the `\noalloc\` check missing methods and rejecting valid ones

A release build checks at link time that `\noalloc\` methods don't allocate. The result could depend on how your `ponyc` was built, and on `--static`.

The check could miss a method that the compiler inlined everywhere, such as a method of a primitive or a struct, or a behaviour. If the method allocated, the program linked anyway. This happened with `--static`, and with a `ponyc` that was built without runtime bitcode, such as one built with gcc or MSVC. This program now gets an error in every release build:

```pony
class Foo
  let n: U64
  new create(n': U64) => n = n'

primitive Maker
  fun \noalloc\ make(n: U64): Foo => Foo(n)

actor Main
  new create(env: Env) =>
    env.out.print(Maker.make(env.args.size().u64()).n.string())
```

The check also rejected methods that don't allocate. You can now use these in a `\noalloc\` method in every release build:

- `is` and `digestof` on values that can be boxed numbers or tuples, such as an `Any val`
- `==` and `hash` on a `String`
- the math methods of `F32` and `F64`, such as `tan`
- with `--thin-lto`, a call to a `\noalloc\` method in another package

A `\noalloc\` method still can't contain an FFI call. If it calls a method that makes one, that's an error too, unless the compiler knows that the C function doesn't allocate. It knows this for functions such as `memcmp`, but not for your own C functions. If you build your C library for LTO, the compiler could see such a function and accept it before. That's an error now, as it already was for a library that isn't built for LTO.

If a method sent a message, created an actor, made an array bigger, or allocated an object with a `_final`, the error could say that it performs an FFI call. It now says that the method sends a message, creates an actor or allocates.
