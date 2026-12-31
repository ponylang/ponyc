## Fix a crash and slow compiles with deeply nested type aliases

A program that uses libponyc could crash with a stack overflow when it checked a constraint with deeply nested type aliases. That could happen on a thread with a stack of 1 MB, which is the default on Windows. `ponyc` asks for a bigger stack, so it didn't crash. Aliases get deep quickly if each one uses the one before it twice. Here, `T8` and `V8` nest 256 levels deep, and the constraint of `B` could cause the crash:

```pony
class Box[T]

type T0[X] is Box[X]
type T1[X] is T0[T0[X]]
// and so on, to:
type T8[X] is T7[T7[X]]

// V0 to V8 are written in the same way.

primitive P
  fun f[K: Any #any, B: (Box[T8[K]] & Box[V8[K]])]() => None
```

This constraint no longer causes a crash, however many levels the aliases have. Aliases that nest through a union, an intersection or a tuple can still need more than 1 MB with 512 levels. `ponyc` also compiles constraints like this one faster when they nest thousands of levels deep.

The checks now stop at types that nest too deeply. How deep that is depends on how many types each level adds: about 880 levels for the aliases above, and about 290 for `type T0[X] is Box[(X | None)]`. If a check stops, `ponyc` can't tell what the constraint allows, and it can reject a program that it accepted before with an error such as "can't apply capability 'val' to type parameter 'B' because ponyc can't tell which capabilities its constraint allows". To fix that, use types that nest less deeply.
