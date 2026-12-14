## Fix `is` and calls through a union for a value that reached an interface through another type

A program could compile and then run the wrong method through a union, or get `false` from `is` for the same object. This happened when a value of a class reached an interface, or a union that has an interface as a member, through another type, and one of the class's methods returns the class with new type arguments:

```pony
primitive P1
class W[X]

interface I
  fun f(): I
  fun o(): U32

interface J
  fun z(): None
  fun o(): U32

trait A
  fun f(): A
  fun o(): U32

class Q[X] is A
  let _n: U32
  new create(n: U32) => _n = n
  fun f(): Q[W[X]] => Q[W[X]](_n + 1)
  fun o(): U32 => _n

class K
  fun z(): None => None
  fun o(): U32 => 99

actor Main
  new create(env: Env) =>
    let q = Q[P1](7)
    let a: A = q
    let x: (I | J) = a
    let k: (I | J) = K
    let i: I = a
    env.out.print("o " + x.o().string())
    env.out.print("same " + (q is i).string())
```

This printed `o 99`, the result of `K`'s `o`, and `same false`. A call through the union could also run another method or crash, depending on the program. It now prints `o 7` and `same true`.
