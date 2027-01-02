## Avoid an allocation when a method's result becomes a wider type

A trait's method can return a `(U64 | None)` while a class's method returns a plain `U64`. A call through the trait then allocated memory for the number, even if the caller only read it in a `match`. With `--thin-lto`, `ponyc` rejected a `\noalloc\` method that made such a call:

```pony
trait Source
  fun \noalloc\ size(n: U64): (U64 | None)

class Known is Source
  new create() => None
  fun \noalloc\ size(n: U64): U64 => n * 2

class Unknown is Source
  new create() => None
  fun \noalloc\ size(n: U64): None => None

primitive Sizes
  fun \noalloc\ or_zero(s: Source box, n: U64): U64 =>
    match s.size(n)
    | let size: U64 => size
    | None => 0
    end
```

```
error: function 'Sizes_box_or_zero_oWW' is marked \noalloc\ but performs an indirect call (bare lambda)
```

In a release build, `ponyc` now removes that allocation if the caller doesn't keep the value, so this program compiles. It also removes the allocation for a call through an interface, a union or an intersection, and for a tuple that becomes a wider type.

A call can still allocate if more than four types in the program can be the receiver, if the receiver can be a number or `Bool`, like in `(Known | U64)`, or if the method is a bare method.
