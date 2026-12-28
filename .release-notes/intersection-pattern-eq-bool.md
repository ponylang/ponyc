## Fix rejection of intersection value patterns when only one member's `eq` returns `Bool`

When a value pattern in a `match` has an intersection type and its members have an `eq` with different return types, the order of the members decided whether the pattern compiled. This worked with `(EqBool & EqT[T])`, but `(EqT[T] & EqBool)` was an error:

```pony
interface val EqBool
  fun eq(x: U8): Bool

interface val EqT[T: Any val]
  fun eq(x: U8): T

primitive P
  fun f[T: Any val](p: (EqT[T] & EqBool), x: U8): Bool =>
    match x
    | p => true
    else
      false
    end
```

Any object with this type follows the `eq` of both interfaces, so its `eq` returns a `Bool`. The pattern now compiles in either order. One member whose `eq` returns a `Bool` is enough.

A pattern with a union type still needs a `Bool` from the `eq` of every member.
