## Fix contextual element-type inference for array literals

The compiler now infers omitted element types on empty and non-empty array literals consistently across union target types, without depending on union member order.

Previously, four bugs caused valid array literals to fail to compile or depend on union order:

- For empty array literals such as `let it: (Iterator[String iso^] | Iterator[U8]) = [].values()`, the compiler failed to infer `U8` because it kept ephemeral element types (`iso^`, `trn^`, or ephemeral type-parameter forms) that `Array` cannot store.
- For union targets containing both a subtype and a supertype element type such as `let a: (Array[U8] | Array[(U8 | None)]) = [U8(1); None]`, the compiler chose `U8` before checking the elements and then rejected `None`.
- For array literals starting with an untyped numeric literal such as `let a: (Array[U8] | Array[U16]) = [1; U16(2)]`, the compiler stopped checking later elements at `1` and failed with an ambiguous-literal error instead of inferring `U16`.
- For union targets whose equivalent element types cannot form a union — such as `struct` types `S[I1]` and `S[I2]` or bare function types `@{(I1): U8}` and `@{(I2): U8}` where interfaces `I1` and `I2` are subtypes of each other with different parameter names — the compiler picked whichever element type appeared last in the union.

The compiler now accepts the first three cases above, rejects empty array literals whose only expected element type is ephemeral (such as `let it: Iterator[String iso^] = [].values()`) with the standard uninferable-empty-array error, and requires an explicit `[as ...: ...]` element type when a union target has multiple equivalent `struct` or bare-function element types that cannot form a union (including empty literals `[]`, mixed-struct literals `[s; t]`, and bare-lambda literals `[@{(y: I1): U8 => 1 }]`).

Before:

```pony
interface val I1
  fun f(a: U8, b: U8): U8

interface val I2
  fun f(b: U8, a: U8): U8

struct S[A: Any val]

primitive Example
  fun apply(s: S[I1], t: S[I2]) =>
    let empty: (Array[S[I1]] | Array[S[I2]]) = []
    let mixed: (Array[S[I1]] | Array[S[I2]]) = [s; t]
```

After:

```pony
interface val I1
  fun f(a: U8, b: U8): U8

interface val I2
  fun f(b: U8, a: U8): U8

struct S[A: Any val]

primitive Example
  fun apply(s: S[I1], t: S[I2]) =>
    let empty: (Array[S[I1]] | Array[S[I2]]) = [as S[I1]: ]
    let mixed: (Array[S[I1]] | Array[S[I2]]) = [as S[I1]: s; t]
```
