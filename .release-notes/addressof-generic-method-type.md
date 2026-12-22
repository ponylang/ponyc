## Fix `addressof` errors on methods whose signatures use type arguments

`ponyc` rejected some valid programs that take the address of a method whose signature uses type arguments.

The address of a generic method didn't fit an FFI parameter that gives the function's type, when the method's signature used its own type parameters:

```pony
use @register[None](callback: @{(Box box, U8): U8})

class Box
  fun same[A: Any val](a: A): A => a

actor Main
  new create(env: Env) =>
    let b: Box box = Box
    @register(addressof b.same[U8])
```

The address of some methods of an `Array` of structs was rejected with "a struct cannot be used as a type argument":

```pony
use @register[None](callback: Pointer[None])

struct Point

actor Main
  new create(env: Env) =>
    let points: Array[Point] = Array[Point]
    @register(addressof points.values)
```

In a generic class, the address of a method that returns a type like `this->A` was rejected with "only 'this', refcaps, and type parameters can be viewpoints" when you took it through some local variables and fields:

```pony
use @register[None](callback: Pointer[None])

class Holder[A: Any #read]
  let _value: A

  new create(value': A) =>
    _value = consume value'

  fun value(): this->A => _value

  fun setup() =>
    let self: Holder[A] box = this
    @register(addressof self.value)

actor Main
  new create(env: Env) =>
    Holder[String]("a").setup()
```

All of these compile now.
