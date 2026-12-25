## Alias non-last tuple elements so earlier elements cannot mutate a `val`

Tuple literals evaluate their elements left to right, so every element before the last stays live while later sibling elements run. Previously, `ponyc` kept each tuple element's unaliased capability even when the element was not ephemeral (`iso` or `trn` instead of `iso^` or `trn^`). A program could place a non-ephemeral `iso` reference in an earlier tuple element, consume or swap that binding into a `val` in a later element, and then mutate the `val` object through the earlier element:

```pony
class X
  var n: U64 = 0

actor Main
  new create(env: Env) =>
    let x: X iso = recover iso X end
    var v: (X val | None) = None
    ((x, (v = consume x))._1).n = 5
```

`ponyc` now aliases non-ephemeral components of every non-last element in a tuple literal while keeping ephemeral components ephemeral (`iso^` and `trn^` stay ephemeral, non-ephemeral `iso` becomes `iso!` (`tag`), and non-ephemeral `trn` becomes `trn!` (`box`)). The last element of a tuple literal keeps its capability because no later sibling element evaluates after it.

Code that reads or mutates a non-ephemeral `iso`, or mutates a non-ephemeral `trn`, through a non-last element of a tuple literal without consuming it now fails to type check; consume the element into the tuple or operate on the variable directly. Generic functions that build a tuple literal from non-last expressions of an unconstrained type parameter `A` must return `A!` in non-last positions:

Before:

```pony
fun mutate_through_tuple(x: X iso) =>
  ((x, U8(1))._1).n = 5

fun pair[A, B](f1: {ref(): A}, f2: {ref(): B}): (A, B) =>
  (f1(), f2())
```

After:

```pony
fun mutate_through_tuple(x: X iso) =>
  ((consume x, U8(1))._1).n = 5

fun pair[A, B](f1: {ref(): A}, f2: {ref(): B}): (A!, B) =>
  (f1(), f2())
```

In `itertools`, `Iter.zip`, `Iter.zip2`, `Iter.zip3`, and `Iter.zip4` now return iterators yielding tuples with aliased non-last element types (`Iter[(A!, B)]^`, `Iter[(A!, B!, C)]^`, `Iter[(A!, B!, C!, D)]^`, and `Iter[(A!, B!, C!, D!, E)]^`) because calling a later iterator's `next()` could move an `iso` or `trn` element returned by an earlier iterator into a `val` reference. Callers zipping `val`, `ref`, `box`, or `tag` iterators are unaffected; callers zipping an `iso` or `trn` iterator (or an unconstrained generic type parameter `A`) in a non-last position now receive the aliased type (`tag` for `iso`, `box` for `trn`, or `A!`):

Before:

```pony
fun zip_pair[A, B](i1: Iterator[A], i2: Iterator[B]): Iter[(A, B)]^ =>
  Iter[A](i1).zip[B](i2)
```

After:

```pony
fun zip_pair[A, B](i1: Iterator[A], i2: Iterator[B]): Iter[(A!, B)]^ =>
  Iter[A](i1).zip[B](i2)
```

Ephemeral tuple elements (`(consume x, 1)`), functions that return a non-ephemeral value in the last element of a tuple (such as `ArrayPairs.next()` and `Iter.enum()`), tuples whose elements are auto-consumed in return position, variables bound to a tuple holding `iso` or `trn` elements (`let t: (X iso, U8) = (consume x, 1); t._1.n = 5`), destructuring assignment targets, `match` patterns, and `as` tuple casts continue to work as before.
