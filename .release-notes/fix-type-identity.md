## Fix equivalent types being treated as different types, and different types as one

You can write one type in more than one way. `Box[(U8 | None)]` and `Box[(None | U8)]` are the same type. With `type List is (None | Array[List])`, so are `Box[List]` and `Box[(None | Array[List])]`. The type checker accepted one where the other was expected, but the running program treated them as two types. A `match` could take the wrong branch, and with an exhaustive `match`, that meant reading an object as if it were another type:

```pony
class Box[T]
  let n: USize = 42

actor Main
  new create(env: Env) =>
    let u: (Box[(U8 | None)] | String) = Box[(U8 | None)]
    match u
    | let b: Box[(None | U8)] => env.out.print("Box: " + b.n.string())
    | let s: String => env.out.print("String of size " + s.size().string())
    end
```

This printed `String of size 42`. It now prints `Box: 42`.

The opposite could happen too. Two different types could be treated as one when a type alias was inside its own type argument, or when a recursive type alias had different type arguments. With `type Id[X] is X`, `Array[Id[Array[Id[String]]]]` and `Array[Id[Array[Id[U32]]]]` were mixed up, so a `match`, an `iftype` or a method call could use the code for the wrong one.

An actor could also handle a message wrongly. With `let w: Worker[(None | U8)] = Worker[(U8 | None)]`, a message sent through `w` could run a different behavior, crash the program or do nothing, unless the program sent the same message to a `Worker[(U8 | None)]` somewhere else.

Different ways of writing one type are now one type in the running program, with the exceptions below. That includes generic primitives, so `P[(String | None)] is P[(None | String)]` is now true. It also includes lambda types and interfaces with the same methods.

If you use interfaces with no methods as markers, they no longer keep types apart. The type checker already treated `Door[Open]` and `Door[Closed]` as one type here. A `match` on an `Any` with a case for each used to tell them apart, and now it always takes the first case:

```pony
interface Open
interface Closed
class Door[State]
```

Use primitives as the markers instead, and each `Door` takes its own case:

```pony
primitive Open
primitive Closed
class Door[State]
```

`ponyc` limits how big a type can get and how deeply it can nest, so that it doesn't run forever on a class that uses itself with an ever-growing type argument. Those limits missed growth through a type alias. `ponyc` compiled this program, but it mixed up the types past the first few:

```pony
type Batch[X] is Array[X]

class Stream[A]
  fun batched(n: USize): USize =>
    if n == 0 then 0 else 1 + Stream[Batch[A]].batched(n - 1) end
```

It's now an error, as it already was with `Array[A]` in place of `Batch[A]`. A type argument that doesn't grow can also reach the limits now, if it has 32 or more generic aliases nested inside each other, or 10 or more of an alias like `type OrArray[X] is (X | Array[X])` that uses its type parameter twice. Fewer are enough if there are other generic types around or inside them, or if the alias uses its type parameter more often.

Some types that the type checker accepts for each other are still separate in the running program, and a `match` between them can still take the wrong branch. The main ones are a type argument with `X iso!` where the other type has `X tag`, `X trn!` where the other has `X box`, and a union that gets a redundant member through a type alias or a type argument. With `type OrBox[X] is (X | C box)`, `Box[OrBox[C ref]]` is still separate from `Box[C box]`. The reverse is still true of types that differ only in a `^`: `Box[String iso]` and `Box[String iso^]` are one type in the running program.
