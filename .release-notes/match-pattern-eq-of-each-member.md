## Fix rejected match patterns with a union type whose members have different `eq` methods

If the value pattern of a `match` had a union type, or a type parameter with a union as its constraint, `ponyc` could reject it even though each member of the union can call its own `eq`:

```pony
class E1
  fun ref eq(that: E1 box): Bool => true

class E2
  fun box eq(that: E1 box): Bool => true

primitive P
  fun f(x: (E1 ref | E2 val), y: E1): Bool =>
    match y
    | x => true
    else
      false
    end
```

The `eq` of `E1` needs a `ref` and the `eq` of `E2` needs a `box`, so an `E1 ref` and an `E2 val` can both call their own `eq`. But `ponyc` checked the `E2 val` against the `fun ref` of `E1`, and reported "eq cannot be called on this pattern". The same comparison written as `x == y` compiled. Now the pattern compiles too.

A match supplies the first argument of `eq`, so it never uses the default argument of that parameter. `ponyc` could still reject a match inside that default argument, because "the default argument uses itself". Now it compiles.

A match does use the default arguments of the other parameters. So they can't contain a match that can call the same `eq`, just as they can't contain such a call with `==`. `ponyc` didn't report that if only some members of the union have the parameter. A program that compiled before can now get an error:

```pony
class val V

class E1
  fun box eq(that: V): Bool => true

class E2
  fun box eq(that: V, deep: Bool = match V | P.leaf() => true else false end): Bool => deep

primitive P
  fun leaf(): (E1 | E2) => E1
```

The error is "default argument of parameter 'deep' of 'E2.eq' uses itself through default arguments". Use a default argument that doesn't call the same `eq`, such as `deep: Bool = true`.
