## Fix valid values rejected for a type parameter with another type parameter in its union constraint

When the constraint of a type parameter is a union with another type parameter in it, you can now use a value as that type parameter if it fits every type that the union allows. That includes the types that the other type parameter allows. `ponyc` rejected this with "function body isn't the result type":

```pony
class C

primitive P[A: (C box | C tag), B: ((A & C box) | C box)]
  fun f(c: C ref): B => c

actor Main
  new create(env: Env) => P[C box, C box].f(C)
```

If the other type parameter can be any subtype of a trait or an interface, the value can't fit all of those, so that's still an error. It isn't one if a class is beside the type parameter in an intersection, as in `B: ((A & C ref) | C box)`.

Because `ponyc` now knows that such a value always fits, some programs stop compiling:

- In a `match` on a `C ref`, a case or an `else` after `let b: B` is an error, because nothing can reach it. An `as B` is an error too, because it can't fail.
- The elements of `[b; c]`, with a `b: B` and a `c: C ref`, now have the type `B`. If you need an `Array[(B | C ref)]`, write that type.
