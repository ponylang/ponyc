## Fix capability soundness and target-type preservation in `as` casts

Casting an unconstrained type parameter with `as` to `iso`, `trn`, or a generic target type could succeed at runtime when the value had an incompatible capability, allowing code to mutate a `val` object:

```pony
class Foo
  var n: U64 = 0

primitive P
  fun f[T](x: T): Bool =>
    try
      ((consume x) as Foo iso).n = 5
      true
    else
      false
    end

actor Main
  new create(env: Env) =>
    let a: Foo val = Foo
    P.f[Foo val](a)
```

These unsafe casts now raise `error` at runtime instead of breaking reference capabilities. When the operand is a union combining an unsafe type parameter member with a safe member (such as `(T | Foo iso)` cast to `Foo iso`), compilation fails when instantiated with an incompatible type argument.

`as` casts now preserve the exact capability, `^`, and `!` of the target type:

- Casting a non-ephemeral value to a union that mixes an aliased type parameter with a non-ephemeral `iso` or `trn` member (such as `(T! | Foo iso)` or `(T! | Foo trn)`) now compiles.
- Casting a consumed value to a non-ephemeral `iso` or `trn` target (plain, tuple, or union, such as `(consume x) as Foo iso`, `(consume x) as Foo trn`, or `(consume x) as (T! | Foo iso)`) now produces non-ephemeral `iso` or `trn` instead of ephemeral `iso^` or `trn^`. Callers that bind, pass, or widen the cast result to `val` or `ref` must write `^` explicitly:

```pony
// Before
let y: Foo iso = (consume x) as Foo iso
let z: Foo val = (consume x) as Foo iso

// After
let y: Foo iso = (consume x) as Foo iso^
let z: Foo val = (consume x) as Foo iso^
```

- For a type parameter `P` constrained to `#any*`, casting an aliased operand to `P!` now compiles.
- Casting to `Foo iso!` or `Foo trn!` now produces `Foo iso!` or `Foo trn!` instead of `Foo tag^` or `Foo box^`.
- Casting an ephemeral operand to an ephemeral type-argument target (such as `make() as A^` with `A = Foo iso^`) now compiles and runs.

Matching or casting an aliased `iso!` or `trn!` operand against a trait or interface pattern now rejects unsound capability upgrades, such as matching `(T iso! | U val)` against `U val` when `T` and `U` are traits. Programs that relied on such an unsound `match` now fail to compile; match against a concrete class that does not implement the aliased trait instead:

```pony
// Before (fails to compile when T and U are traits)
match x // x: (T iso! | U val)
| let u: U val => ...
end

// After (B implements U and not T)
match x
| let b: B val => ...
end
```

Matching or casting a union containing `Any trn!` against a tuple pattern (such as `(Any trn! | (Foo box, NoSup iso))` matched against `(Foo box, NoSup iso)`) now treats `Any trn!` as `box` rather than `trn`, accepting valid tuple matches that previously failed.

Casting or matching a non-ephemeral `iso` or `trn` operand against a trait or interface `val`, `ref`, or `box` target remains tracked in [ponylang/ponyc#7012](https://github.com/ponylang/ponyc/issues/7012).
