## Fix calls and matches through an interface that a value reached through another type

A program could compile and then print a wrong value, take the wrong `match` branch, or crash. This happened when a value of a class reached an interface through another type, and one of the class's methods returns the class with new type arguments:

```pony
primitive P1
class W[X]

interface I
  fun f(): I
  fun o(): U32

trait A
  fun f(): A
  fun o(): U32

class Q[X] is A
  let _n: U32
  new create(n: U32) => _n = n
  fun f(): Q[W[X]] => Q[W[X]](_n + 1)
  fun o(): U32 => _n

actor Main
  new create(env: Env) =>
    let a: A = Q[P1](1)
    let i: I = a
    env.out.print("o " + i.o().string())
```

This printed a number such as `o 1967680080` instead of `o 1`. The compiler accepted the program because `Q[P1]` is a subtype of `A`, and `A` is a subtype of `I`, but the code it generated for `I` didn't include `Q[P1]`. The same happened when the type in between was an interface or intersection that the program uses as a type, a constraint of a type parameter that the class lists after `is`, or the trait of a default method that returns `this` as `I`. The program now prints `o 1`, and a `match` against `I` takes the `I` branch.

A program that calls `f` through `I` and also uses `Q[P1]` as an `A` now fails to compile with `reached the maximum type instantiation depth of 128 during reachability analysis`. Compiling `f` for `Q[P1]` needs `f` for `Q[W[P1]]`, which needs `f` for `Q[W[W[P1]]]`, without end. This includes a program that calls `f` through `I` only on other types. Some of these programs compiled before, because the compiler had wrongly left `Q[P1]` out of `I`. A program that called `f` through `I` on a `Q[P1]` crashed.
