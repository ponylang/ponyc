## Fix rejected method calls on a tuple element of a consumed `iso` or `trn`

If you read a tuple element through a consumed `iso` or `trn` and called a method on it, `ponyc` could reject the call even though every type argument allows it:

```pony
class C1
  fun ref touch() => None

class C2
  fun box touch() => None

class Two[A, B]
  let pair: (A, B)
  new create(a: A, b: B) => pair = (consume a, consume b)

primitive P
  fun f[A: (C1 iso | C2 ref), B: Any box](h: Two[A, B] trn) =>
    (consume h).pair._1.touch()
```

The other element, a `B`, is never sendable. So a `C2 ref` becomes a `val` when you read it here, but a `C1 iso` stays an `iso`. You can call `touch` on both. `ponyc` treated the element as a `val` in both cases, so it reported "receiver type is not a subtype of target type". Now the program compiles.
