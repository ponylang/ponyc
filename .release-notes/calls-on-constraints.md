## Fix valid calls rejected when a constraint rules out a type

In a `\noalloc\` method, and while a field is consumed, `ponyc` checks every method that a call can run. If the type of the object is a type parameter, some types in its constraint can be impossible. `ponyc` didn't leave all of those out, so it rejected valid programs.

In this program, `A` is always a `FastTrait`, because no type is both a `Slow` and a `Slower`. The method in `FastTrait` is `\noalloc\`, but the call was an error:

```pony
trait tag FastTrait
  fun \noalloc\ tag name()

class Slow
  fun tag name() => None

class Slower
  fun tag name() => None

primitive Caller
  fun \noalloc\ run[A: ((FastTrait | Slow tag) & (FastTrait | Slower tag))](a: A) =>
    a.name()
```

`ponyc` now also rules out types in these cases:

- The constraint has a `B!` in it, where `B` is another type parameter, as in `[B: (Bad val | Safe val), A: ((Bad ref | Safe val) & B!)]`.
- The type arguments of a class, a trait or an interface have a type parameter in them, and the class doesn't have all methods of the interface, or it provides the trait only with other type arguments.
- The constraint has many unions of traits and interfaces. `ponyc` gives up after a number of combinations, and it now needs fewer of them.

Some calls in a `\noalloc\` method that compiled before are errors now. If the constraint allows an actor whose method is a behaviour, a `\noalloc\` method can't make the call, because it sends a message. `ponyc` only gave you that error for some orders of the types in the constraint. It accepted this program:

```pony
trait tag FastTrait
  fun \noalloc\ tag name()

class Fast is FastTrait
  fun \noalloc\ tag name() => None

actor FastActor is FastTrait
  be \noalloc\ name() => None

primitive Caller
  fun \noalloc\ run[A: (FastTrait & (Fast tag | FastActor))](a: A) =>
    a.name()
```

With `((FastActor | Fast tag) & FastTrait)`, it was already an error. To fix such a program, leave the actor out of the constraint:

```pony
primitive Caller
  fun \noalloc\ run[A: (FastTrait & Fast tag)](a: A) =>
    a.name()
```

The call is also an error now if `ponyc` can't tell whether the constraint allows the actor, or if there are too many combinations of types to check them all. For example, `ponyc` can't tell if `A` is in the type arguments of a trait in its own constraint, as in `A: (Sortable[A] & (Fast tag | FastActor))`.
