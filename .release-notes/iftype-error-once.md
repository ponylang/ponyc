## Fix an error in the type of an `iftype` condition being reported twice

If the type on the right of an `iftype` condition, or of a method's `iftype` guard, had an error in it, you got the same error twice:

```pony
class G[X: U8]

primitive P
  fun f[A: Any #any]() =>
    iftype A <: G[String] then None end
```

You get "type argument is outside its constraint" once now.
