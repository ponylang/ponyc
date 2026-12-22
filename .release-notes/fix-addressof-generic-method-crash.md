## Fix compiler crash on `addressof` a generic method inside generic code

The compiler crashed when a program took the address of a generic method and a type argument of that method used a type parameter of the enclosing method or type:

```pony
use @register[None](callback: Pointer[None])

class val Box
  fun id[A: Any val](a: A): A => a

primitive Caller
  fun register[A: Any val](b: Box) =>
    @register(addressof b.id[A])

actor Main
  new create(env: Env) =>
    Caller.register[U8](Box)
```

The crash also happened when the type argument was left out and the default that replaced it used one of those type parameters, and when a type argument in a `box` method used `this->`, as in `addressof b.id[this->Array[U8] ref]`. These programs now compile.
