## Reject unconsumable union and intersection types

Previously, ponyc dropped invalid members from union and intersection types instead of rejecting those types. In positions where types must be non-ephemeral (parameters, locals, fields, match captures, and array element types), ponyc dropped ephemeral members such as `iso^` and `trn^`. In `consume <cap>` expressions on a union or intersection, ponyc dropped members whose capability could not convert to `<cap>`.

Dropping those members caused three bugs:

- ponyc crashed with a segmentation fault when compiling a function that returns a parameter typed as a union of ephemeral types, such as `(String iso^ | Array[U8] iso^)`.
- ponyc accepted a parameter typed as an `iso^` intersection, such as `(String iso^ & Stringable tag)`, so a program could duplicate an `iso` reference.
- ponyc dropped an unconvertible member in `consume <cap>` on a union, typing `consume box` on `(A ref | B tag)` as `A box^` even when the runtime value was a `B`.

ponyc now rejects any union or intersection type that contains an invalid member in non-ephemeral positions or in `consume <cap>` expressions. Previously, `consume <cap>` on an intersection with an unconvertible member compiled because ponyc dropped that member. ponyc now rejects that expression with `can't consume to this capability`. Narrow the variable to the convertible type before consuming, or consume to a capability that all members can convert to, such as `tag`.

Before:

```pony
let x: (A iso & B tag) = recover C end
let y = consume val x
```

After:

```pony
let x: A iso = recover C end
let y = consume val x
```

For destructive field assignment on an ephemeral receiver, such as `(consume c).f = ...` where `f` has type `(U8 | A ref)`, ponyc now preserves ephemeral union members (such as `A iso^` or `A trn^`) in the assignment's result type instead of dropping them. When the adapted result type is an incompatible intersection, ponyc now reports an error instead of aborting.
