## Check the receiver's capability when taking a method's address

`addressof` on a method didn't check that the receiver could call that method. A `ref` method's address could be taken through a `val` or `box` receiver and passed to C, which could then call it and change an object that Pony treats as immutable:

```pony
use @foo[None](p: Pointer[None])

class C
  var y: I32 = 0
  fun ref bump() => y = y + 1

actor Main
  new create(env: Env) =>
    let c: C val = recover val C end
    @foo(addressof c.bump)
```

This now fails to compile with "receiver type is not a subtype of target type". `addressof` now checks the receiver as a call `c.bump()` does. Because C can pass any argument values and keeps the result, an `iso` or `trn` receiver is accepted only when the method's parameter and result types allow it. Take the address through a receiver that could make the call:

```pony
    let c: C ref = C
    @foo(addressof c.bump)
```

The same check applies to `this` in a constructor before every field has a value, as it does for a call. Give the fields their values first, or give them default values.
