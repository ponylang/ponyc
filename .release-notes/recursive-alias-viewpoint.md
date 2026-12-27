## Fix recursive type aliases losing a viewpoint on themselves

A recursive type alias can put a viewpoint on itself, as `box->Json` does here:

```pony
use "collections"

type Json is (None | String | Map[String, box->Json])

actor Main
  new create(env: Env) =>
    let inner = Map[String, box->Json]
    inner("name") = "pony"

    let outer = Map[String, box->Json]
    outer("inner") = inner
```

The compiler lost that viewpoint when it expanded the alias, so a type and its own definition didn't match. The last line of this program got the error "argument not assignable to parameter". A `match` on such a type could get "this pattern can never match" for a valid pattern or crash the compiler. The result could also depend on whether the alias was declared before or after its use.

The compiler now keeps the viewpoint, so programs like this one compile.

The compiler also accepted some wrong types because of this. With `type S is (None | Array[Array[box->S]])`, it could take an `Array[S]` where the type calls for an `Array[box->S]`. That's now an error.
