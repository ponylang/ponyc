## Fix slow type checking of type aliases that nest through tuples

Type aliases where each level uses the one below in more than one tuple took exponential time and memory to type check:

```pony
type P0 is A
type P1 is ((P0, B) | (P0, B, B))
type P2 is ((P1, B) | (P1, B, B))
// and so on
```

Each level doubled the time and memory that `ponyc` needed to check a parameter, a local variable, a call or a return value of that type. At 20 levels, a parameter took more than 6 GB. Now it takes about 120 MB, a little more than an empty program. Aliases like `type P1 is ((P0 | None), (P0 | None))` and `type P1 is (P0 | (P0, B))` had the same problem, and they are faster now too.

Some uses still take about twice as long with each level, or more:

- Building a program that calls a method with a parameter of such a type. Only the type check is faster.
- A field with such a type. That includes a variable that a lambda captures and an argument of a partial application.
- A viewpoint such as `box->P2`, a `match` on such a type, and `recover` of one.
- `consume val x`, or `consume` to another capability, when that changes the capability of a type in the tuples.
- Using or consuming a local variable, when its tuples have an `iso^` or a `trn^`, or have an `iso` or a `trn` next to a `ref` or a type parameter.

Type arguments are now also inferred when tuples with the same type use different aliases for it, as long as the members of each union come in the same order. In this example, `pair` returns an array of one tuple type, and `split` needs that to infer `A` and `B`. The call to `split` was an error before:

```pony
type Opt[X] is (X | None)

class C

primitive G
  fun pair[X, Y](x: X, y: Y): Array[(X | Y)] => Array[(X | Y)]
  fun split[A, B](a: Array[(A, B)]) => None

  fun go(x: (Opt[C], U32), y: ((C | None), U32)) =>
    split(pair(x, y))
```

When aliases repeat very often in tuples, an error can now show the name of an alias where it used to show the tuples written out. The name can have a `^` or a `!` after it.
