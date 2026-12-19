## Reject ephemeral receivers and `fun iso`/`fun trn` methods in `addressof`

Taking the address of a non-bare method (`addressof r.m`) produces a bare lambda type whose first parameter has the receiver's type. Bare function parameters cannot be ephemeral (`iso^` or `trn^`), and calling a `fun iso` or `fun trn` method requires an ephemeral receiver with no automatic recovery.

Previously, `ponyc` did not reject ephemeral receivers in `addressof`:

```pony
use @sink[None](p: Pointer[None] tag)

class C
  fun trn take() => None

actor Main
  new create(env: Env) =>
    @sink(addressof (recover trn C end).take)
```

For always-ephemeral receivers (`C iso^`, `C trn^`, or `A^` for `A: C iso`), `ponyc` failed with `illegal type for parameter` pointing at the class, local, or parameter declaration instead of the `addressof` expression. For generic receivers that are `iso^` or `trn^` for some instantiations (such as `(consume x)` where `x: A` and `A: C #send` or `A: C #any`), `ponyc` compiled the program without reporting an error. For `fun iso` and `fun trn` methods on non-ephemeral `iso` or `trn` receivers, `ponyc` printed `Perhaps you meant to consume this variable` even though consuming the receiver produces an illegal ephemeral parameter.

The compiler now rejects these directly at the `addressof` expression:

- For `addressof` on a `fun iso` or `fun trn` method, `ponyc` reports `can't take the address of a 'fun iso' method` or `can't take the address of a 'fun trn' method`.
- For `addressof` on a non-bare method, `ponyc` reports `invalid receiver type for addressof` when the receiver type is ephemeral or is an incompatible intersection. It reports the same error when the receiver type can instantiate to `iso^` or `trn^` for some type arguments or enclosing receiver, including inside unions, intersections, type aliases, and viewpoints such as `ref->A^` or `this->A^` in a class `fun box`.

Generic code that took the address of a non-bare method on a consumed receiver whose type parameter can be `iso` or `trn` no longer compiles, even when instantiated only with `val` or `tag`. Keep the receiver unconsumed when taking the method's address:

```pony
// Before
fun register[A: C #send](x: A) =>
  @sink(addressof (consume x).noop)

// After
fun register[A: C #send](x: A) =>
  @sink(addressof x.noop)
```
