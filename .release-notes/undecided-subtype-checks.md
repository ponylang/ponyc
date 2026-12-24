## Fix crashes and rejected programs from wrong subtype checks

`ponyc` could reject a valid program when the methods of a generic interface return the same interface with its type arguments reordered or dropped. This one failed with "receiver type is not a subtype of target type":

```pony
interface T[A, B, C]
  fun drop(): T[A, None, B]
  fun swap(): T[B, A, B]
  fun name(): String

class G[A, B, C]
  fun drop(): G[A, None, B] => G[A, None, B]
  fun swap(): G[B, A, B] => G[B, A, B]
  fun name(): String => "G"

actor Main
  new create(env: Env) =>
    let t: T[None, String, None] = G[None, String, None]
    env.out.print(t.swap().drop().name())
```

The same could happen with an interface that has several generic methods that return it again, such as a `map_left` and a `map_right`, and with two recursive type aliases that are the same type, written with different numbers of levels.

These programs compile now, and a `match` or an `iftype` that tests for such a type can take a branch that it skipped before. `ponyc` still stops when the types keep getting larger, or when a comparison takes too many steps.

Other programs compiled although `ponyc` couldn't decide whether a type is a subtype of an interface. It treated the type as not being one, and there was no error. A `match` could then take the wrong case or crash, and a method call could crash. Now that's a compile error. Here, comparing `Grow[U8]` with `Loop` leads to `Grow[Wrap[U8]]`, then to `Grow[Wrap[Wrap[U8]]]`, and never ends:

```pony
class Wrap[A]

class Grow[A]
  fun next(): Grow[Wrap[A]] => Grow[Wrap[A]]

interface Loop
  fun next(): Loop

actor Main
  new create(env: Env) =>
    let any: Any ref = Grow[U8]
    match any
    | let l: Loop => env.out.print("loop")
    else
      env.out.print("something else")
    end
```

This program printed "something else". Now it fails with "cannot decide whether Grow[U8 val] is a subtype of Loop, and the program uses both". An `iftype` condition that `ponyc` can't decide is an error too. So is using two types like `Array[X]` and `Array[Y]` when `ponyc` can't decide whether they're the same type.

`ponyc` reports the error when a program uses both types, even if it never uses a value of the first type as the second one, so it can reject a program that ran correctly. To fix the error, change the interface to a trait, and list it after `is` on the classes that should be subtypes of it:

```pony
trait Loop
  fun next(): Loop

class Grow[A] is Loop
  fun next(): Grow[Wrap[A]] => Grow[Wrap[A]]
```
