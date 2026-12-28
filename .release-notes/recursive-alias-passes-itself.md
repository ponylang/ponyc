## Fix a compiler crash when a recursive type alias passes itself to another alias

The compiler crashed if a recursive type alias passed itself to an alias that uses its type parameter with a `^` or a `!`:

```pony
type Aliased[X] is Array[X!]
type Tree is (None | Aliased[Tree])
```

The example now compiles. `Tree` is the same type as `(None | Array[Tree!])`.
