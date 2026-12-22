## Fix pony-doc dropping parentheses in nested viewpoint types

`pony-doc` could document the wrong type for a method that a type inherits when the left side of a viewpoint was itself a viewpoint. For example, `Holder` inherits `view` here:

```pony
trait Viewer[V: Any #any, T: Any #read]
  fun view(x: V^->T) => None

class Holder[A: Any #read, B: Any iso, C: Any #read] is Viewer[A->B, C]
```

The documentation for `Holder.view` showed the type of `x` as `A->B^->C`, which means `A->(B^->C)`. It now shows `(A->B^)->C`.
