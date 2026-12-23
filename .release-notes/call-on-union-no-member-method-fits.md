## Fix rejected calls on unions in generic code

Calling a method on a union in generic code could fail to compile when no single member's method could stand in for all the others:

```pony
class CA
  new create() => None
  fun m(a: (U32 | None)): (U32 | None) => a

class CB
  new create() => None
  fun m(a: (U32 | String)): (U32 | String) => a

interface W
  fun m(a: U32): (U32 | None | String)

primitive P
  fun apply[X: W box](x: X): (U32 | None | String) => x.m(7)

actor Main
  new create(env: Env) =>
    env.out.print(P[(CA box | CB box)](CA).string())
```

Both classes can take a `U32`, and `W` covers both results, so this is a valid program. `ponyc` still rejected it:

```
can't find a compatible 'm' method on type '(CA ref | CB ref)'
```

The program now compiles and prints `7`.

The same error could happen without generics, when the members of the union had different capabilities and one of the methods used `this->` in a parameter or result type. Those calls compile now too.

We also fixed a related problem with `match` in generic code. A value pattern whose type is a type parameter could match a value that the constraint's `eq` doesn't take:

```pony
class Data
  var n: U32 = 0

class Reads
  new create() => None
  fun eq(a: (U32 | Data box)): Bool =>
    match a
    | let d: Data box => d.n == 0
    else
      false
    end

interface TakesU32
  fun eq(a: U32): Bool

primitive Matches
  fun apply[X: TakesU32 box](x: X, a: (U32 | Data tag)): Bool =>
    match a
    | x => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    env.out.print(Matches[Reads box](Reads, Data).string())
```

This printed `true`. `Reads.eq` read a field of an object that `Matches` only had a `tag` for, so it could read an object while another actor was writing to it. Now the pattern only matches a `U32`, as `TakesU32` says, and the program prints `false`.

A value pattern whose type is an intersection of private types no longer crashes the compiler.
