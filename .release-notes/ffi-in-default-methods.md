## Allow FFI calls in the default methods of traits and interfaces

You can now call a C function in a default method or behaviour of a trait or an interface. Before, that was an error: `Can't call an FFI function in a default method or behavior`.

```pony
use @llabs[I64](x: I64)

trait Distance
  fun position(): I64

  fun from_zero(): I64 => @llabs(position())

class Point is Distance
  let _x: I64

  new create(x: I64) => _x = x

  fun position(): I64 => _x

actor Main
  new create(env: Env) =>
    env.out.print(Point(-5).from_zero().string())
```

The call uses the `use @` declaration in the trait's package. A type from another package that gets the method doesn't need a declaration of its own.

A struct can't get a default method that takes the address of a method of `this`, such as `@register(addressof this.callback)`. A struct needs its own version of such a method.
