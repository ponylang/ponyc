## Fix consumed-field check falsely rejecting same-named types from other packages

A Pony program can consume a `var` field and reassign it in the same expression. Previously, if a type `Box` consumed a field `c` and another package defined a different `Box` with a `var c` field, accessing `c` on an `other.Box` instance in the reassignment expression or in a called function failed with `Cannot reference consumed field or a field of the same type after consume or in any function called.`. Similarly, if `Box` consumed a nested field `inner.c`, consuming `inner` on an `other.Box` instance in a called function failed with `Cannot consume parent object of a consumed field in function call tree.`.

The compiler now compiles both cases when the types come from different packages. The compiler still rejects accessing a `var` field of the same name on the consumed field's owner type and consuming a parent field on the enclosing type.
