## Fix ephemeral intersection compatibility and viewpoint-adapted generic checks

Previously, assigning to a `var` field of a compatible intersection type through an ephemeral receiver, such as `(consume c).f = consume ab`, failed when viewpoint adaptation produced ephemeral `iso^` or `trn^` capabilities on multiple intersection members. `ponyc` aborted compilation on bare intersection fields and dropped the intersection member when the field was a union. Instantiating a generic `T^` with an intersection where some members are ephemeral and others are not (such as `(A iso^ & B iso)`) left the non-ephemeral members unconsumed. Compatible viewpoint-adapted intersections such as `(B box & this->A trn)` or `(B box & T->A trn)` (where `T: Any #read`) also failed to compile.

These assignments, generic instantiations, and compatible viewpoint-adapted intersections now compile with their ephemeral or viewpoint-adapted types. `ponyc` reports a compile error for assignments whose viewpoint-adapted intersection is incompatible. For example, assigning to a field of type `(A ref & B box)` through an ephemeral `C iso^` or `C trn^` receiver adapts the field type to `(A iso^ & B val)` or `(A trn^ & B val)`, so the assignment fails to compile.

`ponyc` now also rejects several intersection and generic viewpoint cases that previously compiled:

- `ponyc` now requires every branch of a union inside an intersection to be capability-compatible with the other intersection members. As a result, `ponyc` rejects unsound types such as `((A iso | B val) & D iso)`. `ponyc` also rejects intersections whose union includes a disjoint branch with an incompatible capability, such as `((C ref | None) & T ref)`. Remove the incompatible branch from the intersection or move it outside the intersection.
- In positions where types must be non-ephemeral (such as parameters, locals, and fields), `ponyc` rejects intersections combining an ephemeral type parameter constrained to `#any` or `#send` with `tag` or `#alias`, such as `(T^ & A tag)` or `(T^ & T!)`.
- For a generic value recovered to `val` (such as `let v = recover val get_t() end` where `T: I[T] #read`), `ponyc` now rejects assigning the `this->T` result of a `box` method on `v` back to `T`.
- When you instantiate a generic type with an aliased or ephemeral form of `T` alongside an unaliased `T` (such as `C[T!, T]` or `C[T^, T]` for `T: Any #send`), `ponyc` now rejects passing `T!` to a `this->T` parameter on `C[T!, T] trn` and rejects returning `this->T` as `T^` on `C[T^, T] trn`.

Before:

```pony
let x: ((C ref | None) & T ref) = C
```

After:

```pony
let x: (C ref & T ref) = C
```
