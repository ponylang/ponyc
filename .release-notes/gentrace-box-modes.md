## Fix GC tracing of tuples held through union types

When a tuple was held through a union type that includes tuple types or interfaces, such as `((T tag, None) | Any val)`, an actor's garbage collector could read the fields of an object inside it that another actor was still changing, which could crash the program. It could also free objects that code could still reach.

For example, here `B` only ever holds the `C` as `T tag`, but its collector read the fields of the `C` while `Main` kept replacing them:

```pony
trait T

class C is T
  var s: Array[U8] iso = recover Array[U8] end

actor B
  var _held: ((T tag, None) | Any val) = None

  be take(x: ((T tag, None) | Any val)) =>
    _held = x

actor Main
  var _c: C iso = C

  new create(env: Env) =>
    B.take((_c, None))
    replace()

  be replace() =>
    _c.s = recover Array[U8] end
    replace()
```

Programs like this one no longer crash or free objects that are still in use. Sending or collecting a value whose type is a union of many tuple types is also faster.
