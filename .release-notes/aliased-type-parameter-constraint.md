## Fix type parameters constrained by `X!` being usable as `X`

A type parameter constrained by an alias of another type parameter, such as `Y` in `[X, Y: X!]`, could be used as that other type parameter. When `X` is `iso`, `Y` is `tag`, so this turned a `tag` into an `iso` and let a program change a `val` object:

```pony
class A
  var x: U64 = 0
  fun ref set(v: U64) => x = v

primitive Bad
  fun forge[X, Y: X!](y: Y): X =>
    y

actor Main
  new create(env: Env) =>
    let a: A val = recover val A end
    let a_tag: A tag = a
    Bad.forge[A iso, A tag](a_tag).set(42)
```

The compiler accepted using `Y` as `X` whether `X` had no constraint, a capability-set constraint such as `A #any`, or a union constraint, through longer chains such as `[X, Y: X!, Z: Y]`, and inside lambdas and object literals. It now rejects such a program, and the error includes:

```
X #any ! is not a subtype of X #any: #any! is not a subcap of #any
Y #alias ^ is not a subtype of X #any: Y's constraint is X #any !
```

Related checks also let `X!` stand in for `X`. A type argument whose capability is an alias of `X`'s could be given where `X`'s own capability was required, as in `G[X, Y]` with `class G[X2, Y2: X2]` and `Y: X!`, `g[X, X!](x)` with `fun g[X2, Y2: X2]`, or `C[X]` with `class C[X2, Y2: X2 = X2!]`. And a method whose type parameter is constrained by `X` could implement a trait method whose type parameter is constrained by `X!`. The compiler now rejects such code unless `X` has a capability-set constraint on a class, such as `X: A #any`. It still accepts that case because of a separate problem with how it checks a type argument against a type parameter that has such a constraint.

When aliasing every capability `X` can have gives that same capability, as with `X: A #read`, a `Y` can still be used as an `X`, and a `Y` can always be used as an `X!`.

A few valid programs no longer compile. Inside `iftype X <: A val`, `iftype X <: A box` or `iftype X <: A ref`, a `Y` can't be returned as an `X`, even though `Y` then has `X`'s capability. Narrow both type parameters instead:

```pony
class A

primitive P
  // Before: compiled, now rejected
  fun f[X: A #any, Y: X!](y: Y): (X | None) =>
    iftype X <: A val then y else None end

  // After: compiles
  fun g[X: A #any, Y: X!](y: Y): (X | None) =>
    iftype (X, Y) <: (A val, A val) then y else None end
```

Assigning such a `Y` to a variable of type `X` there was already rejected. The same happens when an `iftype` narrows a type parameter in the middle of a chain, as in `fun f[X: A #any, Y: X, Z: Y!](z: Z): (X | None) => iftype Y <: A #read then z else None end`. A constraint cycle that contains a `!`, such as `fun f[X: Y!, Y: X](x: X): Y => x`, is also rejected now, even though the constraints force `X` and `Y` to have the same capability, and aliasing doesn't change that capability.

A `!` written in a type parameter's constraint now keeps its meaning inside lambdas and object literals. A `!` or `^` written in a method's result type, or in the type of a parameter that a partial application leaves open, now keeps its meaning in that partial application. Code like this failed to compile before and compiles now:

```pony
class Box2[T]

primitive P
  fun id[X](x: X!): X! => x
  fun lambda[X, Y: Box2[X!]](y: Y): Box2[X!] => {(y': Y): Box2[X!] => y'}(y)
  fun partial[X](x: X!): X! => (P~id[X]())(x)
```
