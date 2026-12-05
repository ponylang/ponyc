## Fix reading a field through a `tag` typed as a viewpoint

A `tag` can't be read, but `ponyc` let a program read a field through one when the receiver's type was a viewpoint, such as `box->Z` with `Z` an `iso` type parameter, or `this->Foo iso` in a `box` method. Both are `tag`, so such a method could accept a `tag` to an object that another actor owns and read its fields while that actor writes them. The check only looked at the field's type after the viewpoint, and the viewpoint of a `val` or `tag` field never showed that the receiver was a `tag`. `ponyc` now checks the receiver too and reports `can't read a field through ...`.

This also rejects reading a field of an `iso` field from a `box` method, which compiled before:

```pony
class Foo
  var v: U8 = 7

class C
  var f: Foo iso = Foo

  fun box h(): U8 => f.v
```

In a `box` method, `f` is `this->Foo iso`, which is a `tag`. To read through it, use a `ref` method, or keep the field as something readable from `box`, such as `Foo ref`.
