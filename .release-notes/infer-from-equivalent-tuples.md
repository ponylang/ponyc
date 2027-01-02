## Fix type argument inference for unions of equivalent tuples

`ponyc` makes one tuple of the tuples in a union if they're subtypes of each other. A call couldn't infer a type argument from such a union if there was an alias in one of the tuples. Here, `both` already worked, but `aliases` didn't:

```pony
interface val WidthFirst
  fun area(width: U32, height: U32): U32

interface val HeightFirst
  fun area(height: U32, width: U32): U32

type Same[A] is A

primitive Example
  fun both[A: Any val](x: ((WidthFirst, A) | (HeightFirst, A))) => None
  fun aliases[A: Any val](
    x: ((WidthFirst, Same[A]) | (HeightFirst, Same[A])))
  =>
    None

  fun apply(shape: WidthFirst) =>
    both((shape, U8(1)))
    aliases((shape, U8(1)))
```

Both calls compile now.

A call could also infer a type argument from a union that isn't one tuple. That happened if all the tuples in it were the same, or if they were subtypes of each other but an element allows other capabilities in one than in the other, such as `(C ref | C box)` and `C box`. You have to write the type argument for these two calls now:

```pony
class C

primitive Before
  fun first[A](x: (A, Any)) => None
  fun apply(
    capabilities: ((U8, (C ref | C box)) | (U8, C box)),
    twice: ((U8, U16) | (U8, U16)))
  =>
    first(capabilities)
    first(twice)

primitive After
  fun first[A](x: (A, Any)) => None
  fun apply(
    capabilities: ((U8, (C ref | C box)) | (U8, C box)),
    twice: ((U8, U16) | (U8, U16)))
  =>
    first[U8](capabilities)
    first[U8](twice)
```

You don't have to write a tuple twice to get such a union. A `class Pair[A]` with a `fun get(): ((A, Bool) | (U8, Bool))` gives you one for a `Pair[U8]`.

If `ponyc` can't tell whether the tuples are equivalent, the error says that now, and not that the type argument couldn't be inferred. It's also an error if the type parameter has a default type argument. `ponyc` used to take the default then. Write the type argument instead.
