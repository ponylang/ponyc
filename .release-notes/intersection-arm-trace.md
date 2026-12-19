## Fix GC tracing of an object held through an intersection in a union

When a value's type was a union with an intersection member, such as `((T1 ref & T2 ref) | U tag)`, the garbage collector could trace an object as if it matched the intersection when it matched only one part of it. An object that provided `T1` and `U` but not `T2` was traced as `ref`, though it could be held only through `U tag`. If another actor had a writable reference to that object and was changing it, the collector could read the object's fields while they changed.

```pony
trait T1
trait T2
trait U

class C is (T1 & U)
  var x: String = ""

actor Writer
  let _c: C

  new create(c: C iso) =>
    _c = consume c

  be write() =>
    _c.x = _c.x + "a"

actor Main
  var held: ((T1 ref & T2 ref) | U tag | None) = None

  new create(env: Env) =>
    let c: C iso = recover iso C end
    held = c
    Writer(consume c).write()
```

Here `Main` holds the `C` only as `U tag`, and `Writer` changes it. `Main`'s garbage collector traced the `C` as `ref`, so it could read the `C` while `Writer` changed it. The collector now traces an object through an intersection member only when the object provides every part of that intersection. An object in a tuple that is itself held through a union or an interface, such as the `C` in a `((((T1 ref & T2 ref) | U tag), U8) | None)`, can still be traced as `ref`; issue #7992 tracks that case. In a program that uses a generic type with both `iso` and `iso^` (or `trn` and `trn^`) in its type arguments, such as both `G[String iso]` and `G[String iso^]`, the collector can still trace such an object as `ref`. Issue #8005 tracks that case.
