## Fix wrong default type arguments with a generic type alias

`ponyc` rejected some valid programs with "can't find definition of 'Y'", or crashed. It happened when a type parameter's default used another type parameter in a viewpoint such as `box->X`, or with a `!` or a `^`, and the type argument for `X` was a generic type alias that was declared later or in another package:

```pony
class C
  fun f(a: Pair[Id[U8]]) => None

class Pair[X, Z = Array[box->X]]

type Id[Y] is Y
```

If `Id` was declared before `C`, the program compiled. Now it compiles in either order.

If a different type or type parameter named `Y` was in scope where `Pair` was used, there was no error, and the default had that type in it. Now the default has the alias's type argument in it. A program that relied on the wrong type no longer compiles.
