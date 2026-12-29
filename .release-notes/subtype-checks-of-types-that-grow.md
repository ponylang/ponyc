## Fix valid programs rejected because `ponyc` stopped comparing types too early

`ponyc` gives up on comparing a type with an interface if the types that it compares on the way keep growing. It gave up too early, so some programs whose types stop growing after a while were rejected with "right side must be a subtype of left side", or with "cannot decide whether" one type is a subtype of the other:

```pony
class Wrap[X]

interface Steps
  fun one(): Steps
  fun two(): Steps

class Shift[A, B, C, D, E]
  fun one(): Shift[U8, Wrap[A], Wrap[B], Wrap[C], Wrap[D]] => one()
  fun two(): Shift[U8, Wrap[Wrap[A]], Wrap[Wrap[B]], Wrap[Wrap[C]],
    Wrap[Wrap[D]]] => two()

actor Main
  new create(env: Env) =>
    let steps: Steps = Shift[U8, U8, U8, U8, U8]
```

Each call puts a `U8` in front, wraps the other type arguments and drops the last one. So there are only 31 types to compare. Now this compiles.

The same goes for types that don't grow but have a lot of combinations. A builder with ten type parameters, where each method changes one of them from `No` to `Yes`, has 1,024 types, and that was too many for `ponyc`. Now it compiles. With 11 type parameters like that, there are still too many.

`ponyc` still rejects a program if it can't decide whether a type that the program uses is a subtype of an interface, for example because the types grow forever.

Because `ponyc` can now decide more of these, it can also find that the cases of a `match` cover every possible value. If such a `match` has an `else`, you get the error "match is exhaustive, the else clause is unreachable". If it has more cases after that, you get "match contains unreachable cases". An `as` to an interface that the type is now known to fit gives "Cannot cast to subtype". Remove the `else`, those cases or the `as` to fix it.
