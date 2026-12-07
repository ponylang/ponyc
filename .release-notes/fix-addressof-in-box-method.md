## Fix a compiler crash on `addressof` through `this` in a `box` method

Taking the address of a method on `this`, or on a field read through `this`, inside a `box` method crashed the compiler:

```pony
use @register[None](self: C box, cb: Pointer[None])

class C
  fun apply(value: I32): I32 => value * 2

  fun setup() =>
    @register(this, addressof this.apply)
```

This now compiles. The function pointer takes the receiver as the method sees it, here a `C box`.
