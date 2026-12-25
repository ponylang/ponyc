## Reject a bare lambda that can send a message as an FFI argument in `_final`

In a `_final`, you can't create actors or send messages. But you could pass a bare lambda that does so to a C function:

```pony
use @register[None](callback: @{(): None})

actor A

primitive Maker
  fun @make() => A

class C
  fun _final() =>
    @register(@{() => A})
    @register(Maker~make())
    let callback = @{() => A}
    @register(callback)
```

If C calls the lambda while `_final` runs, it creates an actor. Now each of these calls gives the error "_final cannot create actors or send messages". The same is true in each method that your `_final` calls.

`ponyc` checks the body like the body of a method that you call. So you also get this error if the lambda calls a method on a value whose type is, for example, a trait or a union, or a generic method that sends a message only for other type arguments.

You can still pass a value whose type is a bare lambda type, such as a field `let callback: @{(): None}` of an actor. The type doesn't say which lambda it is, so `ponyc` doesn't check it. That way, the `_final` of an actor can pass a stored callback to a C function that unregisters it.
