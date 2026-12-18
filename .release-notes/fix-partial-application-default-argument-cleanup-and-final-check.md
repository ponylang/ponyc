## Fix cleanup and the `_final` check being skipped for a default argument of a partial application

When you call a partial application and leave out an argument that has a default, the call evaluates the default. Two things went wrong with that default. A direct call was not affected.

Cleanup code in the default did not run when an error passed through it. A `with` block did not call `dispose`, and a `try` did not run its `then` clause when its `else` clause raised an error.

```pony
use @printf[I32](fmt: Pointer[U8] tag, ...)

class D
  new create() => None
  fun v(): U8 ? => error
  fun dispose() => @printf("disposed\n".cstring())

primitive P
  fun f(a: U8 = try with d = D do d.v()? end else 0 end): U8 => a

actor Main
  new create(env: Env) =>
    let g = P~f()
    g()
```

`g()` did not call `dispose`, so this program printed nothing. It now prints `disposed`, as a program that calls `P.f()` already did.

A `_final` method can't create actors or send messages. The compiler accepted a `_final` method that did so through such a default.

```pony
actor A
  new create() => None

primitive P
  fun f(a: A = A): U8 => 0

class C
  fun _final() =>
    let g = P~f()
    g()
```

This compiled. It's now rejected with "_final cannot create actors or send messages", as a direct call `P.f()` in `_final` already was.

A default that sends a message is rejected too. So is a default that calls a method on an interface, trait or union value, because the method that runs is not known until run time.
