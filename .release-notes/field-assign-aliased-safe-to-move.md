## Reject assigning an unconsumed `trn` to a `trn` receiver's field whose type is not safe to write

`ponyc` compiled assignments of an unconsumed `trn` value into a `trn` receiver's field whose declared type is not safe to write (such as a `box` field). A program could then recover the receiver to `val` and mutate that `val` field through the original `trn` reference:

```pony
class Boxed
  var f: String box = ""

actor Main
  new create(env: Env) =>
    let i: Boxed trn = recover trn Boxed end
    let t: String trn = recover trn String .> append("orig") end
    i.f = t
    let v: Boxed val = consume i
    t.append("-mutated") // mutated v.f, a String val
```

`ponyc` now rejects `i.f = t` with `not safe to write right side to left side`, because aliasing an unconsumed `trn` produces `box`, which is not safe to write into a `trn` receiver. Consume the value when moving it into the field:

```pony
i.f = consume t
```

The same rule applies when the right-hand side is a viewpoint-adapted `->` type whose aliased capability is not safe to write into the receiver (such as an unconsumed `trn->ref` field read `a.b` written into a `trn` receiver, or `trn^->trn` written into an `iso` receiver). For a field read through a `trn` container, consuming the container as `(consume a).b` remains valid for a `trn` receiver; for a `trn->trn` binding `x`, `consume x` remains valid for a `trn` receiver.

During automatic recovery of method calls and constructor calls, `ponyc` now rejects viewpoint-adapted arguments whose aliased capability is not safe to write into the receiver or constructed object (such as a `trn^->trn` argument for an `iso` receiver or constructed object, or an unconsumed `trn->ref` argument for a `trn` receiver or constructed object). During automatic recovery of `addressof` method references, `ponyc` now accepts `trn` and `trn->trn` parameters on a `trn` receiver. `ponyc` also now preserves `^` for `iso->iso^` and `trn->trn^` viewpoint adaptation, and rejects arrow types that can yield `iso^` or `trn^` from an ephemeral left side (such as `A^->B` or `A->B^->X`) as parameter, local, or field types.

The `right side type:` note on `not safe to write right side to left side` errors now points at the right-hand side expression and shows the right-hand side's type instead of the target field's ephemeral type (such as `Foo ref^`).
