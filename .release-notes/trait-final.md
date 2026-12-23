## Check a trait's default `_final` in the trait

A `_final` can't create actors or send messages. If a trait has a default `_final` that does, you only got the error when a type used the trait and didn't have a `_final` of its own. Now you get it for the trait, once, also if nothing uses the trait.

A provider can replace any method of a trait with one that sends a message. So a call on `this` in a trait's `_final` is an error too, whatever the method does in the trait and in the providers. This compiled before if `close` didn't send anything in the types that use `Resource`:

```pony
trait Resource
  fun tag close() => None
  fun _final() => close()

class File is Resource
```

Write the `_final` in the types that need it. There, the compiler knows which `close` it calls:

```pony
trait Resource
  fun tag close() => None

class File is Resource
  fun _final() => close()
```

The check covers every `iftype` branch and specialization of the trait's `_final`, also one that the types in your program never use. This is an error now, although `File` never runs the branch that sends:

```pony
actor Log
  be closed() => None

trait Resource[A: Any val]
  fun _final() =>
    iftype A <: U8 then Log.closed() end

class File is Resource[String]
```

Calls on a concrete type, such as a primitive with the code to clean up, still work in a trait's `_final` if they don't send anything.
