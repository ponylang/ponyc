## Report an error in the type written for an object literal's field or a lambda capture once

`ponyc` could report one mistake in the type written for an object literal's field twice, and one in the type written for a lambda capture three times. For example, this gave "type argument is outside its constraint" twice at the same place:

```pony
class B[A: U8]

class C
  fun f() =>
    object
      let y: (B[String] | None) = None
    end

actor Main
  new create(env: Env) => None
```

Now `ponyc` reports it once.
