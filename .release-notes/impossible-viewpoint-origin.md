## Fix compiler crash on a viewpoint through a type parameter with an invalid constraint

`ponyc` could crash when a type parameter that no type can satisfy was on the left side of `->`. Nothing is both a `String val` and a `String ref`, so nothing can be a `T` inside this `iftype`:

```pony
trait T1
class C is T1

primitive P
  fun f[T: String val](x: T) =>
    iftype T <: String ref then
      let g: T->T1 ref = C
    end
```

`ponyc` now reports an error instead. It's the same error that you get for this `iftype` with any other code in the branch:

```
type parameter constraint has no valid capability
```

The same crash happened with `iftype T <: (U8, U8)`, and when the constraint was a type alias for a tuple or for a viewpoint, as in `[T: Pair]` with `type Pair is (U8, U8)`. You now get an error that says what the constraint contains.
