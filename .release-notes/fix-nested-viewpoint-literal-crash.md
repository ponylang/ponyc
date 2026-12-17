## Fix compiler crash when a numeric literal is given a nested viewpoint type

The compiler crashed when the expected type of a numeric literal was a viewpoint of a viewpoint:

```pony
class G[X: Any #any, Y: Any #any, Z: (Real[Z] val & Number)]
  fun bar() =>
    let a: X->Y->Z = 2
```

It now reports an error, because the literal's type isn't a subtype of `X->Y->Z`.
