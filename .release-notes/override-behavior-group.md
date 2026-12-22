## Fix error when overriding an inherited behavior that has an `iftype` specialization

A class, struct or primitive can provide a trait with a behavior if it overrides the behavior with its own `fun tag`. If the trait also had an `iftype` specialization of the behavior, `ponyc` rejected that override, even when the type arguments made the specialization's guard always false or always true:

```pony
trait Pinger[A: Any val]
  be ping() => None
  be ping() iftype A <: U8 => None

class C is Pinger[U16]
  new create() => None
  fun tag ping() => None
```

This failed with `cannot add a behaviour (ping) to a class`. It now compiles.

If the type arguments don't decide the guard, as in `class C[B: Any val] is Pinger[B]`, the class also has to define `ping` with that guard. The error now points to the specialization that the class doesn't override.
