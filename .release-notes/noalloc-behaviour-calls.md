## Reject calling a behaviour from a `\noalloc\` method

Calling a behaviour sends a message, and sending a message allocates, even when the behaviour itself is `\noalloc\`. Type checking still accepted a `\noalloc\` method that called a behaviour, directly or through a trait, and accepted a `be \noalloc\` that implemented a trait's `fun \noalloc\ tag`. Debug builds compiled these programs, and release builds rejected them at link time with an error that said `performs an FFI call`. A `\noalloc\` method could call the trait's `fun` and send a message:

```pony
trait tag T
  fun \noalloc\ tag notify()

actor A is T
  be \noalloc\ notify() => None

primitive Caller
  fun \noalloc\ call_it(t: T) => t.notify()
```

A `\noalloc\` method that calls a behaviour is now a compile error in every build: `a 'noalloc' method cannot call a behaviour, because calling one sends a message`. A behaviour that implements a `\noalloc\` function now fails with `type does not implement its provides list`, and the error explains that a behaviour cannot implement a `'noalloc'` function. A behaviour can still implement a `fun tag` that isn't `\noalloc\`.
