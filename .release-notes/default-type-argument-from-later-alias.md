## Fix wrong default type arguments made from a type alias

The default of a type parameter can be made from another type parameter, such as `X!` or `box->X`. If the type argument for `X` was a type alias that is declared later in the package, the default could get the wrong capability:

```pony
actor Main
  new create(env: Env) => None

  fun f(x: Pair[Doc iso]): Pair[Doc iso, Page iso!] => x

class Pair[X, Y = X!]

class Page
type Doc is Page
```

Here, `Pair[Doc iso]` is `Pair[Doc iso, Page iso!]`, but the compiler made it `Pair[Doc iso, Page ref!]`, so this program was an error. It compiles now. The order of the declarations no longer matters.
