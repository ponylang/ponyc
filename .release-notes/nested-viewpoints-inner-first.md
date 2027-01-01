## Change what a viewpoint of a viewpoint does to a tuple

When two or more elements of a tuple aren't sendable, reading the tuple through a consumed `iso` or `trn` makes those elements `val`, because they could be the same object. With `T: String iso`, `ponyc` applied that rule to `T^->(iso->(A, B))` as though the inner `iso->` weren't there. Reading through an `iso` makes each element sendable, so the rule doesn't apply. `ponyc` now works out the inner viewpoint first, and the elements stay unique:

```pony
class Pair[A]
  let p: (iso->A, iso->A)
  new iso create(a: iso->A, b: iso->A) => p = (consume a, consume b)

primitive P
  fun f[T: String iso, A: Any trn](h: Pair[A] iso): T^->(iso->A) =>
    (consume h).p._1
```

`ponyc` rejected this program before. Now it compiles.

If you wrote a type such as `T^->(U->(String ref, String ref))` for a pair of `val`, and `U` is an `iso`, the elements are now `iso^` and `ponyc` rejects the `val` values. Use `val->` in place of the outer viewpoint. Before:

```pony
primitive P
  fun shared[T: String iso, U: String iso](s: String val):
    T^->(U->(String ref, String ref))
  =>
    (s, s)
```

After:

```pony
primitive P
  fun shared[U: String iso](s: String val):
    val->(U->(String ref, String ref))
  =>
    (s, s)
```

Code that reads from such a type changes too. A local without a declared type is now an `iso` where it was a `val`, so you can't alias it as a `val`. Declare the local as a `val` to keep the old behavior. A `match` on a generic type with such a type argument now matches the case for a pair of `iso^`, and no longer the case for a pair of `val`.

The elements of a type argument such as `T^->(U->(String ref, String ref))` can now be `iso^`, which the constraint `Any #any` doesn't include. `ponyc` then reports "type argument is outside its constraint". Using `val->` in place of the outer viewpoint fixes that as well, and it works for a generic you can't change, such as `Array`. If the generic is yours and you want the unique elements, use `#any*` in its constraint. Before:

```pony
interface box Source[X: Any #any]
  fun box get(): X ?

primitive P
  fun f[T: String iso, U: String iso](
    s: Source[T^->(U->(String ref, String ref))])
  =>
    None
```

After:

```pony
interface box Source[X: Any #any*]
  fun box get(): X ?

primitive P
  fun f[T: String iso, U: String iso](
    s: Source[T^->(U->(String ref, String ref))])
  =>
    None
```

`ponyc` also treats `B`, `box->B`, `trn->B` and `ref->B` alike when one of them is beside the element you read. They are sendable for the same type arguments. Before, `ponyc` rejected an assignment between the first elements of a consumed `(A, B)` and a consumed `(A, box->B)`.

`ponyc` accepted some programs that could turn a `val` into a `trn^`. In this one, `X` is `T^->(A trn)`. If `A` is a tuple like `(C ref, C val)`, the first element of `pair()` is a `val` in the class and a `trn^` in the interface. Now `ponyc` rejects the class. Use `val->` in place of the outer viewpoint in both methods. Before:

```pony
interface PairOf[T: String trn, A: Any #read, X: Any #any*]
  fun box pair(): T^->(A, X) ?

class Both[T: String trn, A: Any #read]
  let x: val->A
  let y: Source[T^->(A trn)] box
  new create(x': val->A, y': Source[T^->(A trn)] box) =>
    x = x'
    y = y'
  fun box pair(): T^->(A, T^->(A trn)) ? =>
    (x, y.get()?)
```

After:

```pony
interface PairOf[T: String trn, A: Any #read, X: Any #any*]
  fun box pair(): val->(A, X) ?

class Both[T: String trn, A: Any #read]
  let x: val->A
  let y: Source[T^->(A trn)] box
  new create(x': val->A, y': Source[T^->(A trn)] box) =>
    x = x'
    y = y'
  fun box pair(): val->(A, T^->(A trn)) ? =>
    (x, y.get()?)
```

`Source` is the interface from the last example.
