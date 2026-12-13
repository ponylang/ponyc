## Reject private constructors on interfaces

An interface can't have private methods, and `ponyc` rejected a private `fun` or `be` on one. It accepted a private constructor, though, written on the interface or inherited from a trait. A type satisfies an interface when it has a matching version of each method the interface declares, so code in another package could declare an interface with only a private constructor and use it to call a class's private constructor:

```pony
// In package lib:
class Secret
  let x: U64
  new _make() => x = 99

// In another package:
use "lib"

interface Maker
  new _make()

primitive Forge
  fun make[A: Maker ref](): A => A._make()

actor Main
  new create(env: Env) =>
    let s: Secret = Forge.make[Secret]()
```

`Forge.make[Secret]()` built a `Secret` through its private constructor. A private constructor on an interface is now a compile error: `interfaces can't have private methods, only traits can`. If you need a private constructor in a type parameter's constraint, use a trait instead. A type provides a trait only when it lists the trait in its `is` clause:

```pony
trait _Maker
  new _make()

class Foo is _Maker
  new _make() => None

primitive Make
  fun make[A: _Maker ref](): A => A._make()
```
