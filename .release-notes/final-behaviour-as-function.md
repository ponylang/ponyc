## Fix `_final` being rejected when it can't send a message

A class can implement a trait's behaviour with a function. If the class's `_final` called one of the trait's own methods, and that method called the behaviour, you got the error "_final cannot create actors or send messages". But the call runs the function of the class, which sends nothing:

```pony
trait tag Cleans
  be cleanup()
  fun tag clean_all() => cleanup()

class C is Cleans
  fun tag cleanup() => None
  fun _final() => clean_all()

actor Main
  new create(env: Env) => C
```

This compiles now. The same goes for a constructor that's called on a type parameter of a generic type, as in `A.create()`, if the type argument is a class.

The check also missed some finalisers that do send a message. If a method of a generic type called itself with other type arguments, only the first ones were checked. You get the error for those now.
