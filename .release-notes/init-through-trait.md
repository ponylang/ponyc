## Fix calling a primitive's `_init` through a trait

Pony code can't call a primitive's `_init`; only the runtime calls it, once, at startup. Calling `_init` on the primitive was rejected, but calling it through a trait that the primitive provides compiled, and ran the primitive's `_init` a second time:

```pony
trait HasInit
  fun _init() => None

primitive P is HasInit
  fun _init() => None

actor Main
  new create(env: Env) =>
    let h: HasInit val = P
    h._init()
```

The compiler now rejects this call with "can't lookup an _init function that a primitive can provide". It does the same for a call through a union or a type parameter that resolves `_init` on such a trait, for a partial application, and for a call in one of the trait's own default methods. A call through an intersection is rejected with "couldn't find '_init'".

The rule covers any trait `_init` that a primitive could provide: a `box` or `val` function with no parameters and no type parameters. Calling such an `_init` through the trait is now rejected even when only classes or actors provide the trait:

```pony
trait T
  fun _init() => None

class C is T

actor Main
  new create(env: Env) =>
    let t: T = C
    t._init()
```

To keep a call like this, give the trait method another name, or call `_init` on the class's own type instead of the trait.
