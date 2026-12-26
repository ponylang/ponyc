## Fix release builds rejecting classes that implement a `\noalloc\` trait behaviour

Release builds could reject a valid program when a non-actor class implemented a trait's `\noalloc\` behaviour with a `\noalloc\` `tag` function that took a wider parameter type, even when no `\noalloc\` function called that method. Calling the behaviour through the trait boxed the argument (such as `U128` into `(U128 | None)`), and the compiler reported a `\noalloc\` heap-allocation error at link time:

```pony
class Holder
  var v: (U128 | None) = None
  new iso create() => None

trait tag T
  be \noalloc\ m(a: U128, h: Holder iso)

class tag C0 is T
  fun \noalloc\ tag m(a: (U128 | None), h: Holder iso) =>
    h.v = a

class tag C1 is T
  fun \noalloc\ tag m(a: (U128 | None), h: Holder iso) =>
    h.v = a

primitive P
  fun f(x: T, h: Holder iso) =>
    x.m(1, consume h)

actor Main
  new create(env: Env) =>
    P.f(C0, Holder)
    P.f(C1, Holder)
```

These programs now compile. A `\noalloc\` function that calls the trait behaviour through a non-`\noalloc\` helper still fails the `\noalloc\` check when a subtype boxes an argument.
