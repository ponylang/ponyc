## Fix crashes and wrong errors when a default type argument uses a later type alias

A default type argument can use another type argument of the same type, as `Y` uses `X` in `class Pair[X: Any #any, Y: Any #any = X!]`. If you gave `X` a type alias that's declared further down, or in a file that the compiler reads later, the compiler could crash. It could also accept a type argument that's outside its constraint, or report an error in a program that has none.

This program crashed the compiler:

```pony
class Pair[X: Any #any, Y: Any #any = X!]

class Reader
  fun read(p: Pair[Tree]) => None

type Tree is (None | Node[Tree])

class Node[X: Any #any, Y: Any #any = X!]

actor Main
  new create(env: Env) => None
```

It compiled if you moved `Tree` to the top of the file. The order of the declarations doesn't matter now.

The compiler also missed an error for some recursive aliases. An alias such as `type Late is (Foo[Late] | Array[Late])` can't be infinitely recursive: it needs an alternative that isn't recursive, such as `None`. The compiler didn't report that if `Foo` had a default type argument such as `Array[X!]`. It does now. To fix the error, add the alternative: `type Late is (None | Foo[Late] | Array[Late])`.
