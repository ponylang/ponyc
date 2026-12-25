## Fix rejection of `\noalloc\` calls when a constraint rules out a type

If an object could have more than one concrete type, a `\noalloc\` method can only call `\noalloc\` functions on it. If the type of that object is a type parameter, `ponyc` checks the types in its constraint. It also counted types that the object can't have, so it rejected valid programs such as this one:

```pony
class Fast
  fun \noalloc\ tag name() => None

class Slow
  fun tag name() => None

class Slower
  fun tag name() => None

primitive Caller
  fun \noalloc\ run[A: ((Fast | Slow) & (Fast | Slower))](a: A) => a.name()

actor Main
  new create(env: Env) =>
    Caller.run[Fast](Fast)
    env.out.print("ok")
```

No type is both a `Slow` and a `Slower`, so `A` can only be a `Fast`, and `Fast.name` is a `\noalloc\` function. Now the program compiles. It also compiles if `Slow` and `Slower` are actors and `name` is a behaviour in them.

`ponyc` still rejects some valid calls where it has to rule out types. For example:

- It only counts `\noalloc\` functions of concrete types. A call with the constraint `((FastTrait | Slow) & (FastTrait | Slower))`, where `FastTrait` is a trait, is still an error, even if no actor in the program implements `FastTrait`.
- If only one type is left, its function still has to be `\noalloc\`, unless the constraint also names that type outside a union. For example, a call with `((Slow | Slower) & (Slow | Third))` is an error, and a call with `((Slow | Slower) & Slow)` isn't.
- In a constraint such as `(B! & (Fast | Slow))`, where `B` is another type parameter, it doesn't combine the types in `B`'s constraint with the other types.
- If there are too many combinations of types, it stops before it has checked them all.
