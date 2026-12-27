## Fix type aliases of tuples being rejected on the right side of an `iftype`

When the left side of `<:` in an `iftype` condition or guard was a tuple of type parameters, you couldn't use a type alias for the tuple on the right side. The compiler said that the supertype isn't a tuple.

```pony
type Entry is (String val, U8)
type Two[X, Y] is (X, Y)

primitive P
  fun one[A: Any val, B: Any val](a: A, b: B): String =>
    iftype (A, B) <: Entry then a else "" end

  fun two[A: Any val, B: Any val](a: A, b: B): String =>
    iftype (A, B) <: Two[String val, U8] then a else "" end

  fun guarded[A: Any val, B: Any val](a: A, b: B): String
    iftype (A, B) <: Entry
  =>
    a

  fun guarded[A: Any val, B: Any val](a: A, b: B): String => ""
```

All of these now compile. Each condition means the same as one with the tuple written in place of the alias. The tuple still needs as many elements as the left side.
