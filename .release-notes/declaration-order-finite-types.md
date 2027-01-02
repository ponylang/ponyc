## Fix valid programs rejected because of the order of their methods

The order in which types declare their methods could decide whether a program with recursive generic types compiled. `ponyc` rejected this valid program. It accepted the same program if `m2` was the last method of `I`:

```pony
interface I[A, B, C, D, E]
  fun m2(): I[E, D, D, C, C]
  fun m1(): I[C, B, B, D, B]
  fun m0(): I[None, A, B, A, E]

trait T[A, B, C, D, E]
  fun m2(): T[E, D, None, C, C]
  fun m1(): T[None, B, B, D, B]
  fun m0(): T[None, B, B, A, E]

actor Main
  new create(env: Env) => None
  fun g(t: T[U8, String, (U8, None), U8, (U8, None)])
    : I[U8, String, (U8, None), U8, (U8, None)]
  =>
    t
```

The methods of `I` and `T` never make the type arguments larger, so there is a limited number of types to compare. `ponyc` could stop before it had compared them all, and then it rejected the program. This program now compiles with its methods in any order.

If two types like these don't match, the error now says which methods don't match. It no longer says that the comparison takes too many steps. If the mismatch is many types away, the error shows only the first part of the way to it.

`ponyc` now also rejects some programs that it accepted when it couldn't compare the types. In the example above, each `T` with those type arguments is also an `I` with the same ones. So a `match` on that `T` with a case for that `I` can't get to its `else`, and `ponyc` reports that the `else` is unreachable. In the same way, it reports a case that can't be reached and an `as` that isn't needed. Remove the code that the error is about. For example, this compiled before:

```pony
type AnI is I[U8, String, (U8, None), U8, (U8, None)]
type AT is T[U8, String, (U8, None), U8, (U8, None)]

primitive P
  fun name(t: AT): String =>
    match t
    | let i: AnI => "an I"
    else
      "something else"
    end
```

Now it has to be:

```pony
primitive P
  fun name(t: AT): String =>
    match t
    | let i: AnI => "an I"
    end
```

A program can now take longer to compile if comparing two of its types goes through thousands of combinations of type arguments. `ponyc` still stops when a comparison takes too many steps or its types get too large, and then the order of the methods can still matter. It can also matter for types that can grow without end, for types that lead to a method with an `iftype` guard, for some recursive generic methods, and for a type parameter with a union in its constraint.

`ponyc` still rejects types like these if they add to a union through a type alias, such as `M[A]` with `type M[X] is (X | None)`. Write `(A | None)` instead. It also still rejects them if a method passes on a type argument as `iso->A` or `trn->A`.
