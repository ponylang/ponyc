## Fix writes to a `val` through the value of a `try`, `with`, or loop

Some code runs after the value of an expression has been evaluated: the `then` clause of a `try`, the `dispose` calls of a `with` block, and the condition of a loop, which includes `has_next` in a `for` loop. That code could move an `iso` or a `trn` object into a `val`, while the value of the expression was still an `iso` or a `trn`. The program could then change the `val`. This one printed `5`:

```pony
class X
  var n: U64 = 0

actor Main
  var _x: X iso = recover X end
  var _shared: (X val | None) = None

  fun ref share() =>
    _shared = (_x = recover X end)

  fun check() ? =>
    if _shared isnt None then error end

  new create(env: Env) =>
    // `share` moves the object into a `val` before the write.
    (try check()?; _x else recover X end then share() end).n = 5

    match _shared
    | let x: X val => env.out.print(x.n.string())
    end
```

Such a value now has the type of an alias: `tag` for an `iso`, and `box` for a `trn`. For a type parameter `A` that can be an `iso` or a `trn`, it is `A!`. The program above no longer compiles. The same applies to the value of a `break` or a `return` that leaves a `try` with a `then` clause or a `with` block.

You need to change code that uses such a value as an `iso` or a `trn`, even if nothing moved the object. Consume a local variable. For a field, or for a variable from outside a loop, use it after the block:

Before:

```pony
let x: X iso = recover X end
(try check()?; x else recover X end then share() end).n = 5
```

After:

```pony
let x: X iso = recover X end
(try check()?; consume x else recover X end then share() end).n = 5
```

A value that is already consumed or newly created keeps its type. So does a local variable or parameter that a function returns, because Pony consumes it. Pony doesn't consume the value of a `break`, so a local variable there needs `break consume x`.

A generic function that returns such a value has to return `A!`, or `A` needs a constraint that rules out `iso` and `trn`, such as `Any val`:

Before:

```pony
fun final[A](i: Iterator[A]): A ? =>
  while i.has_next() do i.next()? else error end
```

After:

```pony
fun final[A](i: Iterator[A]): A! ? =>
  while i.has_next() do i.next()? else error end
```

`Iter.last` in `itertools` has the same body, so it now returns `A!` instead of `A`. This makes no difference for an iterator of `ref`, `val`, `box`, or `tag` values. For an `iso` iterator you get a `tag`, and for a `trn` iterator you get a `box`. A generic function that returns the result of `last` has to change in the same way as `final` above.
