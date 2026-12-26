## Fix a rejected `for` loop over `this` in an inherited method

If a trait has a default method with `for x in this`, `ponyc` checked the calls of `has_next` and `next` as calls on the trait, even in a class that inherits the method. So it rejected some uses of the method: in `_final`, and while a field is consumed. This is an example:

```pony
trait Drains
  fun ref has_next(): Bool => false
  fun ref next(): U8 ? => error
  fun ref drain() =>
    for x in this do None end

class Queue is Drains

actor Main
  new create(env: Env) => None
  fun _final() => Queue.drain()
```

`ponyc` said "_final cannot create actors or send messages". It now looks at the methods of `Queue`, as it already did for `this.next()`. A `struct` still can't inherit such a method.
