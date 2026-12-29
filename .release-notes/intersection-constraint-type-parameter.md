## Fix valid values rejected for a type parameter with a class and another type parameter in its constraint

If the constraint of a type parameter is an `&` with a class or a primitive in it, the type argument can only be that class or primitive. But if there was another type parameter in the `&`, you couldn't use a value of the class as that type parameter. `ponyc` rejected this program with "function body isn't the result type":

```pony
trait T
class C is T

primitive P[A: T ref, B: (A & C ref)]
  fun f(c: C ref): B => c

actor Main
  new create(env: Env) => P[T ref, C ref].f(C)
```

It compiles now.

Such a value always fits now, so some programs stop compiling:

- In a `match` on a `C ref`, a case or an `else` after `let b: B` is an error, because nothing can reach it. Remove it.
- `c as B` is an error, because it can't fail. Use `c` instead. If nothing else in the method can fail, also remove the `?`.
- The elements of `[b; c]`, with a `b: B` and a `c: C ref`, can now have the type `B`. If you need an `Array[(B | C ref)]`, write that type.

```pony
primitive Before[A: T ref, B: (A & C ref)]
  fun f(c: C ref): B ? => c as B

primitive After[A: T ref, B: (A & C ref)]
  fun f(c: C ref): B => c
```
