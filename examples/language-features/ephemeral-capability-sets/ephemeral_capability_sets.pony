"""
A generic stack and a generic function that move values, such as a `Page iso^`
that nothing else refers to, without making a second reference to them.

A type parameter with `#any*` can be any capability, `iso^` or `trn^`. With
`#send*`, it can be any capability that you can send to an actor, or `iso^`.

* `Source.next` returns an `A`. For a `Page iso^`, the caller gets the only
  reference to the page.
* A variable, field, parameter or pattern can't have the type `A`, because the
  value in it could then get a second reference. It can have the type `A!`,
  which is a `Page iso` for a `Page iso^`, and the same as `A` for a
  `Page val`.
* `Moved[A!]` is what `consume` gives for an `A!`. You can't write `(A!)^`
  without a type alias.

Run `pony-doc --external omit` in this directory. Open the page for `Source`
and follow the links under **Known implementors** to compare `NewPages` and
`SamePage`.
"""
