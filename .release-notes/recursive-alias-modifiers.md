## Fix compiler crash when a recursive type alias passes itself through several aliases

`ponyc` could crash or run out of memory if a recursive type alias passed itself through several levels of aliases, and one of them used its type parameter with a `!` or a `^`:

```pony
class Box[X]

type Wrap[X, Y] is (X | Box[Y!])
type Twice[X, Y] is Wrap[Wrap[X, Y], Y]
type Nested[X, Y] is Twice[Twice[X, Y], Y]

type Tree is Nested[None, Tree]
```

This compiles now.
