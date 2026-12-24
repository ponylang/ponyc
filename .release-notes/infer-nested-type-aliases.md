## Fix slow type checking of values whose type comes from nested type aliases

`ponyc` could take a very long time to type check a function that used a union built from several levels of type aliases, when each level used the one below more than once:

```pony
trait val A
trait val B1
trait val C1
trait val B2
trait val C2

type P0 is A
type L1 is (P0 | B1)
type R1 is (P0 | C1)
type P1 is (L1 | R1)
type L2 is (P1 | B2)
type R2 is (P1 | C2)
type P2 is (L2 | R2)
// and so on, up to P20

primitive Example
  fun f(x: P20) =>
    let y = x
```

Each extra level nearly doubled the time to check a parameter with such a type, and a local whose type `ponyc` inferred from it. The same happened with intersections. The program above took 30 seconds to build with 20 levels, and it takes under 5 now. Other uses of these types can still be slow, for example when the program calls `Example.f`, when a field has such a type, when the aliases are nested in tuples, or when each level writes a `^` after the alias.

Some error messages that print such a type are also shorter now. They print the members of a nested union directly in the outer union. If an alias to a union is used more than once, they print the members of that union once. The same applies to intersections. Take these aliases, where `A`, `B` and `C` are `trait val`s:

```pony
type P is (A | B)
type L is (P | C)
type R is (P | String)
```

An error about a parameter of type `(L | R)` printed `(((A val^ | B val^) | C val^) | ((A val^ | B val^) | String val^))`. It now prints `(A val^ | B val^ | C val^ | String val^)`.
