## Apply a type alias's capability under a viewpoint in its body

A capability written on a type alias reference replaces the capability of each type it reaches in the alias body, including a type on the right side of `->`. When that type wasn't a type parameter, the compiler applied the viewpoint first and then replaced the result's capability, so the viewpoint was lost:

```pony
type B is (box->String ref | U8)

// Before: B iso was (String iso | U8 iso).
// Now: B iso is (String tag | U8 iso), because box->String iso is String tag.
```

The same type written through a type parameter, such as `type B2[T] is (box->T | U8)` with `B2[String ref] iso`, already gave `(String tag | U8 iso)`. The two forms now agree. The same applies when the right side of `->` is an alias written with `!` or `^`, such as `box->S!`: the capability applies to `S`, and then the `!` applies to the result.

Because the viewpoint now applies, some capabilities are weaker than before, and code that relied on the old result no longer compiles. For example, `B ref` is now `(String box | U8 ref)`, so it is no longer a subtype of `(String ref | U8 ref)`. To keep the old type, write it without the viewpoint:

```pony
// Before: B ref was (String ref | U8 ref).
type B is (box->String ref | U8)

// After: write the type you want directly.
type B is (String ref | U8)
```

A capability set such as `#read` on such an alias now leaves a viewpoint in the type, so it can't be used in a type constraint or an `iftype` condition, the same as the type parameter form.
