## Infer a lambda's types only from types that the lambda can have

If you leave out types or a capability in a lambda, `ponyc` takes them from the type that the lambda is assigned to or passed as. It also did that if the lambda can't have that type. In this program, the lambda has one parameter and the function type has two, so the lambda can only be the `Any val`. But `ponyc` made the lambda a `ref`, and gave you an error:

```pony
actor Main
  new create(env: Env) =>
    let f: ({(U8, U8): U8} ref | Any val) = {(x: U8): U8 => x}
```

It compiles now. `ponyc` leaves out each function type that the lambda can't have: its method has another name or a different number of type parameters, its receiver capability doesn't fit the lambda's, the lambda doesn't take its parameters, it isn't partial and the lambda is, or the lambda's own capability doesn't fit. For that, `ponyc` uses the capability that the lambda has after a `recover` around it. An interface whose only method is a constructor or a bare function doesn't count either. If nothing is left, the lambda gets what it would get without an expected type.

So if a lambda can't have any of the function types, it has to have its own types now. That's also true in code that never runs, because no type argument meets a constraint or an `iftype` there. Write the types of the lambda's parameters and its result:

```pony
actor Main
  new create(env: Env) =>
    // Before
    let f: ({(U8, U8): U8} box | Any val) = {(x) => x} val
    let g: ({(U8): U8} box | Any val) = {(x: U16) => 1} val

    // After
    let f: ({(U8, U8): U8} box | Any val) = {(x: U8): U8 => x} val
    let g: ({(U8): U8} box | Any val) = {(x: U16): U8 => 1} val
```

A bare lambda doesn't get its types from two bare lambda types any more, unless they're the same type. Two interfaces with the same methods are different types:

```pony
interface val Width
  fun get(w: U8)

interface val Height
  fun get(h: U8)

actor Main
  new create(env: Env) =>
    let n: U8 = 1

    // Before
    let t: ((U8, @{(Width): U8}) | (None, @{(Height): U8})) = (n, @{(x) => 1})

    // After
    let t: ((U8, @{(Width): U8}) | (None, @{(Height): U8})) =
      (n, @{(x: Width): U8 => 1})
```

If you don't write a receiver capability, a lambda that uses its own `this->` in a type now has a `box` method. Before, it was an error if the method of the expected function type wasn't `box`.

Checking whether a lambda can have a type can take `ponyc` too many steps, for example with interfaces that use themselves with ever larger type arguments. If what the lambda gets depends on that, it's an error now. Write the lambda's types and its capabilities, as in `{box(x: U8): U8 => x} val`.

You can now use `_` for a parameter with a written type in every lambda. Before, `{(_: U8): U8 => 1}` was an error if the lambda wasn't assigned to a function type.
