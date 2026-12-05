## Fix reading a field through a `tag` typed as a viewpoint

A `tag` can't be read, but `ponyc` let a program read a field through one when the receiver's type was a viewpoint, such as `box->Z` with `Z` an `iso` type parameter, or `this->Foo iso` in a `box` method. Both are `tag`, so such a method could accept a `tag` to an object that another actor owns and read its fields while that actor writes them. `ponyc` now rejects such a read with `can't read a field through ...`. That includes a receiver typed by an alias to a viewpoint, such as `V[Z]` with `type V[X] is box->X`.

This also rejects reading a field of an `iso` field from a `box` method, which compiled before. The same holds for a field whose type is an `iso` type parameter.

Before:

```pony
class Foo
  var v: U8 = 7

class C
  var f: Foo iso = Foo

  fun box h(): U8 => f.v
```

In a `box` method, `f` is `this->Foo iso`, which is a `tag`. Read it from a `ref` method instead. Callers then need a `ref` receiver:

After:

```pony
class Foo
  var v: U8 = 7

class C
  var f: Foo iso = Foo

  fun ref h(): U8 => f.v
```
