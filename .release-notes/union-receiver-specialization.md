## Fix a crash when a union receiver's members select different `iftype` specializations

A call through a union receiver whose members have `iftype` specializations crashed while generating code when the members selected specializations with different signatures:

```pony
primitive P1
  fun f[M: Any val](): U8 iftype M <: U8 => 1
  fun f[M: Any val](): (U8 | String) => 0

primitive P2
  fun f[M: Any val](): String iftype M <: U8 => "two"
  fun f[M: Any val](): (U8 | String) => 0

actor Main
  new create(env: Env) =>
    let u: (P1 | P2) = P2
    match u.f[U8]()
    | let n: U8 => env.out.print(n.string())
    | let s: String => env.out.print(s)
    end
```

Now the call through `P2` runs `P2`'s specialization and returns `"two"`.

A call through a union whose members select specializations with different result types is now accepted and typed with the members' default methods' result type. Before, `(Q1[U8] | Q2[U8]).g()` failed with "a member of the union type has an incompatible method signature", and generic code such as `fun apply(q: (Q1[X] | Q2[X])): (U8 | String) => q.g()` failed with "can't find a compatible 'g' method" when instantiated with `X = U8`.

In generic code, when a member's guard can't be decided yet, the call now takes every member's default method. Some generic calls that compiled before are now rejected: one whose members' defaults don't share a signature, and one where a member's default is partial, which now needs `?`.
