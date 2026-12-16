## Fix matching tuples against empty interfaces such as `Any`

Matching or casting a union that contained a tuple member with incompatible element capabilities (such as `((Foo ref, Bool) | F32)`) against an empty interface like `Any val` previously compiled and bound the tuple as `Any val` at runtime, creating a `val` alias of a live `ref` object. Casting an `Any iso` or `Any trn` value to a tuple with incompatible element capabilities using `as` (such as `(consume x) as (Foo iso, Foo iso)`) also compiled and allowed incompatible references to the same object. In addition, casting to an aliased capability using `as` (such as `x as Any iso!` or `x as T!`) produced an unaliased capability instead of producing the aliased type.

A tuple now matches or casts to an empty interface only when every element satisfies the interface's capability and ephemerality. Casting an empty interface to a tuple with incompatible element capabilities using `as` is now a compile error. Casting with `as` to an aliased capability now keeps the aliased result type (such as `Any tag` for `Any iso!` and `T!` for `T!`), so code that uses the result as an unaliased capability is now a compile error. Direct capability-safe matches of a tuple against an empty interface (such as matching `(U8, Bool)` against `Any val`) now compile instead of failing with "this pattern can never match". An `\exhaustive\` match on a `Bool` (or a tuple containing a `Bool`) against a supertype such as `Any val` now compiles.

Generic code that matches `(T^ | (T^, U32))` against `let v: T` when `T` has an empty-interface constraint such as `Any #any` (the default) now fails to compile because `T` can be instantiated with an empty interface such as `Any iso`. Tighten `T`'s constraint to a non-empty trait or interface if `T` does not need to accept empty interfaces.

Before:

```pony
class Container[T: Any #any]
  fun pick(): (T^ | (T^, U32)) ? => error

  fun take() ? =>
    match pick()?
    | let v: T => None
    end
```

After:

```pony
trait NonEmpty
  fun f()

class Container[T: NonEmpty #any]
  fun pick(): (T^ | (T^, U32)) ? => error

  fun take() ? =>
    match pick()?
    | let v: T => None
    end
```
