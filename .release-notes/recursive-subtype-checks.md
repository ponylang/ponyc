## Fix subtype checks that rejected recursive intersections

An intersection whose members provide an interface's methods between them is a subtype of the interface. The compiler rejected one when checking the interface's methods needed the same check again, as here, where `A.f` returns the intersection:

```pony
interface I
  fun f(): I
  fun o()

trait A
  fun f(): (A & B)

trait B
  fun o()

actor Main
  new create(env: Env) => None
  fun g(x: (A & B)): I => x
```

A class or trait with the same shape was accepted. The compiler also could reject an intersection when five or more checks of intersections against different interfaces nested through method results and the intersections' members were needed together, and it could reject an intersection checked at the end of a long chain of other checks, though it accepted the same intersection checked directly.

These programs now compile. The compiler still stops a chain of checks with the same definitions once it is nested inside four others, as for `Iter[A]` with a method that returns `Iter[(B, A)]`.

That limit now applies to intersections checked against an interface too, counting every intersection checked against the same interface. The compiler used to try each member on its own once four intersection checks were nested, so it accepted a chain of five or more checks against the same interface when one member alone provides the interface, though it rejected the same chain when the members were needed together. It now rejects both. For example, it accepted this program, where the type arguments rotate through five orders, and now rejects it, as it rejects the same program with a trait in place of the intersection:

```pony
primitive P1
primitive P2
primitive P3
primitive P4
primitive P5

interface I[T1, T2, T3, T4, T5]
  fun f(): I[T2, T3, T4, T5, T1]
  fun o()

trait A[T1, T2, T3, T4, T5]
  fun f(): (A[T2, T3, T4, T5, T1] & B)
  fun o()

trait B
  fun z()

actor Main
  new create(env: Env) => None
  fun x(ab: (A[P1, P2, P3, P4, P5] & B)): I[P1, P2, P3, P4, P5] => ab
```

Because more types are now subtypes, an `iftype` condition or a `match` that tests for one of these types can now take a branch that it skipped before, and an `else` after such a test can become unreachable. With the types from the first example, this now fails to compile with "match is exhaustive, the else clause is unreachable":

```pony
primitive P
  fun g(x: (A & B)): String =>
    match x
    | let i: I => "i"
    else
      "other"
    end
```

Remove the `else`:

```pony
primitive P
  fun g(x: (A & B)): String =>
    match x
    | let i: I => "i"
    end
```
