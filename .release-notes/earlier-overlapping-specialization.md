## Fix a crash when an earlier `iftype` specialization in a subtype runs in place of the supertype's specialization

A call runs the first `iftype` specialization whose guard holds. A subtype could put a specialization before the one that corresponds to a supertype's specialization, with a signature that the supertype's specialization doesn't allow. A call through the supertype then ran the earlier specialization, and `ponyc` crashed while generating code:

```pony
trait val T
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String)

primitive C is T
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) iftype N <: U16 => "oops"
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) => 0

actor Main
  new create(env: Env) =>
    let t: T = C
    env.out.print(t.f[U8, U16](1, 2).string())
```

For the call to `f[U8, U16]` through `T`, `ponyc` types the result as `U8` from `T`'s `M <: U8` specialization. The call runs `C`'s `N <: U16` specialization, which returns a `String`.

`ponyc` now rejects `C is T`: "an earlier specialization of 'f' has an incompatible signature and might run in place of the specialization that T val selects". The same applies to any signature the override rules reject, such as one that is partial where the supertype's specialization isn't, or that isn't `\noalloc\` where the supertype's specialization is. A program that never called `f` through `T` compiled before, and `ponyc` now rejects it too. When the supertype is an interface that the type doesn't name in its provides list, the type is no longer a subtype of that interface, so a `match` or an `iftype` against the interface no longer treats the type as one.

`ponyc` accepts an earlier specialization when its signature satisfies the supertype's specialization. It also accepts one when its guard shows that the supertype selects one of its own earlier specializations wherever the earlier specialization's guard holds: the earlier guard contains one of the supertype's earlier guards. Every test of that supertype guard, or one test if it is an `or`, appears in the earlier guard, alone, as an `and` clause, or as an element of a tuple test. A subtype passes this way, for example, when it keeps the supertype's order or adds an `and` clause to one of the supertype's guards. When the earlier guard is an `or`, each of its alternatives has to contain an earlier supertype guard. A test appears in another guard only when it tests the same type parameters against the same type. Union and intersection members can come in any order, and a type alias whose type arguments name no type parameter matches the type it names. `ponyc` doesn't check whether one tested type is a subtype of another: an earlier `M <: U8` doesn't contain `M <: (U8 | U16)`. To fix a rejected type, give the earlier specialization a compatible signature:

```pony
primitive C is T
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype N <: U16 => 1
  fun f[M: Any val, N: Any val](m: M, n: N): U8 iftype M <: U8 => 42
  fun f[M: Any val, N: Any val](m: M, n: N): (U8 | String) => 0
```

Or move it after the specialization that corresponds to the supertype's. A type that writes one specialization and inherits the others gets its own specialization ahead of the inherited ones, unless it has the same guard as an inherited one, so write the whole group in the order you need.
