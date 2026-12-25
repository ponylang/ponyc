## Reject an `addressof` in `_final` on a method that can send a message

In a `_final`, you can't create actors or send messages. `ponyc` checks the methods that you call there. It also rejected the `addressof` of a behavior, because C can call it. But it accepted the `addressof` of any other method, even one that creates an actor or sends a message:

```pony
use @register[None](callback: @{(Maker): None}, maker: Maker)

actor A

primitive Maker
  fun make() => A

class C
  fun _final() =>
    @register(addressof Maker.make, Maker)
```

If C calls `make` while `_final` runs, it creates an actor. Now `ponyc` checks the method in an `addressof` like the method in a call. This program gives the error "_final cannot create actors or send messages". The same is true in each method that your `_final` calls.

The receiver must have one concrete type, as for a call. So you also get this error if its type is, for example, a trait, a union or a bare lambda type such as `@{(): None}`.

`ponyc` also rejected a `_final` because of an `addressof` of a behavior in a branch of an `iftype` that doesn't run for the type arguments of the receiver. That compiles now.

As for a call, you can get this error for a generic method that doesn't create an actor or send a message with your type arguments. If you do, move the type parameter from the method to its type:

```pony
// Before: addressof Maker.make[U8] is an error.
primitive Maker
  fun make[X: Any #any]() =>
    iftype X <: A then A end

// After: addressof Maker[U8].make compiles.
primitive Maker[X: Any #any]
  fun make() =>
    iftype X <: A then A end
```
