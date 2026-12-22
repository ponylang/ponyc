## Fix FFI calls in object literals and lambdas ignoring the `ifdef` around them

If you wrote an object literal or a lambda in an `ifdef`, an FFI call in its code didn't use the condition of that `ifdef`. The compiler looked for a declaration of the function for every platform. This failed to compile with "No FFI declaration found for '@getpid' in config: bsd":

```pony
use @getpid[I32]() if linux

actor Main
  new create(env: Env) =>
    ifdef linux then
      let pid = {(): I32 => @getpid()}
      env.out.print(pid().string())
    end
```

It now compiles. If you put a second `ifdef linux` in the lambda to work around this, that still works.

The `_init` and `_final` methods of an object literal in an `ifdef` for another platform don't run any more.

You also couldn't pass a new object to an FFI function if its constructor returns an `iso` and the parameter is a `ref`, `val` or `box`, or `consume` an `iso` for such a parameter. You can now, as for any other function:

```pony
use @set_handler[None](handler: Handler ref)

class Handler

actor Main
  new create(env: Env) =>
    let h: Handler iso = Handler
    @set_handler(consume h)
```

You can give any `Pointer` or a `USize` to an FFI parameter of type `Pointer[None]`. That now also works if the declaration uses a type alias for `Pointer[None]`.

The compiler now reports an error if the argument for a declared parameter, or the result of an FFI function, is a tuple behind a type alias. It already did that for a tuple without an alias. With an alias, C could get each element as a separate argument. Pass the elements one by one instead:

```pony
type Pair is (I64, I64)

// Before
use @take[None](x: Pair)

// After
use @take[None](x: I64, y: I64)
```

For a result, use a struct. If C returns the struct by value, add `\by_value\`:

```pony
use @make[Point \by_value\]()

struct Point
  var x: I64 = 0
  var y: I64 = 0
```
