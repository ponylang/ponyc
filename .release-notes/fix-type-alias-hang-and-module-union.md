## Fix a compiler crash, a hang, and a rejected valid program with type aliases

Assigning a number literal to a variable whose type is a generic type alias could crash or hang the compiler. Each of these assignments did:

```pony
type Q1[X] is X
type Q2[X] is X
type B[Y] is Y
type A[X] is B[X]
type P[X, Y] is (X | Y)
type V[X] is box->X

actor Main
  new create(env: Env) =>
    let q: Q2[Q1[U32]] = 42
    let a: A[U32] = 42
    let p: P[U32, U32] = 42
    let v: V[U32] = 42
```

They now compile.

The compiler also rejected some valid calls to a generic method whose parameter type is a union of two type parameters. This happened when the type arguments used type aliases that have the same name in two different modules:

```pony
use a = "a" // defines `type Foo is U8`
use b = "b" // defines `type Foo is String`

primitive P
  fun f[A, B](x: (A | B)): (A | B) => x

actor Main
  new create(env: Env) =>
    let arr: Array[b.Foo] = Array[b.Foo]
    P.f[Array[a.Foo], Array[b.Foo]](arr)
```

This call failed with `argument not assignable to parameter`. It now compiles.
