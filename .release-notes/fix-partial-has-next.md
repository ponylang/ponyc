## Reject a `for` loop over an iterator with a partial `has_next`

A `for` loop calls its iterator's `has_next()` without `?`. If `has_next` could raise an error, the compiler accepted the loop anyway. An error that `has_next` raised escaped the `for` loop, and no `?` marked where it could happen:

```pony
class Iter
  fun ref has_next(): Bool ? => error
  fun ref next(): U8 => 1

actor Main
  new create(env: Env) =>
    try
      for x in Iter do
        env.out.print(x.string())
      end
    end
```

A `for` loop over `Iter` now fails to compile with "a for loop calls has_next() without a question mark, so has_next can't be partial".

To fix code that hits this, make `has_next` non-partial. If it really can fail, write the loop with `while` and call `has_next()?` yourself:

```pony
let iter = Iter
while iter.has_next()? do
  let x = iter.next()
  // ...
end
```
