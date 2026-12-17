## Fix unsound match captures that need an ephemeral operand

Previously, the compiler accepted unsound `match` captures when a capture (such as `iso`, `trn`, viewpoint-adapted `iso`/`trn`, or a type parameter) required an ephemeral operand. Programs with these captures could violate reference capability isolation, or an exhaustive `match` could execute the wrong case and crash with a segmentation fault at run time.

The compiler now rejects these unsound forms with `this capture is unsound`:

- Matching a union containing an ephemeral member (or a consumed `val`, `ref`, `box`, or `tag` member) alongside a non-ephemeral `iso` or `trn` member that can match the capture.
- Matching a `val`, `ref`, `box`, or `tag` operand (consumed or unconsumed) against a viewpoint-adapted `iso` or `trn` capture or a type-parameter capture, except for existing `(A^ | None)`-style unions with `None` or a stateless sentinel primitive alongside an ephemeral member for the same unconstrained type parameter `A`.
- Matching an intersection that combines an ephemeral member with a non-ephemeral `iso` or `trn` member.
- Matching a tuple, a union of tuples, or a tuple of unions that contains a non-ephemeral `iso` or `trn` element.
- Using an explicit ephemeral capture (`let y: A^`), a parenthesized capture (`(let y: ...)`), a whole-tuple capture (`let t: (iso->A, U32)`), a typed don't-care capture (`let _: ...`), or a value pattern whose `eq` parameter requires an ephemeral value on a non-ephemeral operand.
- Matching a tuple pattern containing a capture that requires an ephemeral operand against a union or non-tuple operand whose matching value is not ephemeral, other than the empty-interface `val` operands described below.

The compiler also rejects two forms with `this capture is unsound` that never broke isolation at run time, because it can't prove the capture safe for every type argument:

- Matching `consume tag x`, where `x` has an unconstrained type-parameter type such as `A`, against an `iso` or `trn` capture such as `let y: Foo iso`. This case never matched at run time, so remove it.
- Matching a `val` operand whose type is an interface with no methods (such as `Any val`), or a union or intersection that contains one, against a tuple pattern with a capture whose type is an unconstrained type parameter, such as `(let x: A, let y: U32)`. This case matched only when the type argument was `val`, `box`, or `tag`. Constrain the type parameter so that every capability it allows can hold a `val` value, for example `A: Any val` or `A: Any #share`.

This tuple match no longer compiles:

```pony
actor Main
  fun m[A](a: Any val): Bool =>
    match a
    | (let x: A, let y: U32) => true
    else
      false
    end

  new create(env: Env) => None
```

Constrain the type parameter:

```pony
actor Main
  fun m[A: Any val](a: Any val): Bool =>
    match a
    | (let x: A, let y: U32) => true
    else
      false
    end

  new create(env: Env) => None
```

Valid matches where an `iso` or `trn` member in a capture union (or in a union inside an intersection capture) cannot match the operand now compile.

When matching a union with an unconsumed `iso` or `trn` member, consume that value. When the capture does not need an ephemeral value, use a capability that does not require an ephemeral operand, such as `box`, `tag`, or an aliased (`!`) capability.

Before:

```pony
class Inner

class Other
  let s: String = "hello"

actor Main
  fun dup[A: Inner ref](x: Inner iso, v: Other val, b: Bool): String =>
    match (if b then x else consume v end)
    | let y: iso->A => "inner"
    | let z: Other val => z.s
    end

  new create(env: Env) => None
```

After:

```pony
class Inner

class Other
  let s: String = "hello"

actor Main
  fun dup[A: Inner ref](x: Inner iso, v: Other val, b: Bool): String =>
    match (if b then consume x else v end)
    | let y: iso->A => "inner"
    | let z: Other val => z.s
    end

  new create(env: Env) => None
```
