## Fix release builds rejecting intersection calls when a `\noalloc\` member has narrower parameters

Release builds could reject valid programs that called a method or took `addressof` on an intersection (or a union containing one) when a non-`\noalloc\` member accepted a wider parameter than a `\noalloc\` member. This happened even when no `\noalloc\` function called that method.

```pony
interface I
  fun @m(a: U128, b: (U32 | None)): (U128 | None)

trait T
  fun \noalloc\ @m(a: U128, b: U32): (U128 | None)

class C is T
  new create() => None
  fun \noalloc\ @m(a: (U128 | None), b: (U32 | None)): (U128 | None) =>
    match b
    | let _: U32 => None
    | None => a
    end

primitive P
  fun call(x: (I & T)): (U128 | None) => x.m(1, None)

actor Main
  new create(env: Env) =>
    P.call(C)
```

In this program, `P.call` calls `x.m(1, None)` through `I`'s signature rather than `T`'s `\noalloc\` signature. Previously, `ponyc` still checked the call as `\noalloc\` because of `T`, so boxing `a` from `U128` to `(U128 | None)` on the `None` branch failed the `\noalloc\` check at link time.

These programs now compile. On an intersection (or a union containing one), `ponyc` counts a member's `\noalloc\` method toward a call or `addressof` only when that member is callable and its parameter types cover the call or `addressof`. For a bare call, the call's arguments must fit the `\noalloc\` member's parameter types. For `addressof`, the function pointer's parameter types must fit. For a non-bare call, the receiver type must permit only arguments that fit.

As a result, when an implementation boxes parameters or results, `ponyc` now rejects a `\noalloc\` caller if the `\noalloc\` member is not callable on the receiver, if a bare call passes an argument outside the `\noalloc\` member's parameter types, or if a non-bare call's receiver type allows arguments outside those parameter types. To update an affected `\noalloc\` caller, pass arguments that match the `\noalloc\` member's signature or narrow the receiver type to exclude the non-`\noalloc\` member:

```pony
// Before (for non-bare `I.m` taking `(String | None)`, `\noalloc\` `T.m`
// taking `String`, `\noalloc\` `U.m`, and an implementation boxing `a`)
fun \noalloc\ f(x: ((I & T) | U)): U32 =>
  x.m(1, "hi")

// After
fun \noalloc\ f(x: (T | U)): U32 =>
  x.m(1, "hi")
```
