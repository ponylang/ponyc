## Reject constructor calls on non-concrete receivers in `\noalloc\` methods before code generation

In `\noalloc\` methods, `ponyc` previously accepted constructor calls (`A.create()` and implicit `A`) on non-concrete receivers before code generation. That let calls on a constructable type parameter constrained by a trait, interface, or intersection with a union of concrete types (such as `A: Make val` or `A: (Make val & (C1 val | C2 val))`) compile in debug builds and uncalled generic methods.

`ponyc` now rejects constructor calls in `\noalloc\` methods whenever the receiver is satisfiable and does not narrow to a single concrete type. Single-concrete-type constructor calls still pass before code generation, and release-build `\noalloc\` verification checks whether they allocate. If existing code hits this error, narrow the type parameter to a single concrete type (for example with an `iftype` check) or remove `\noalloc\` from the calling method:

```pony
interface val Make
  new val create()

primitive ConcreteMake is Make
  new create() => None

primitive Caller
  // Before (rejected: `Make val` does not identify a single concrete type)
  fun \noalloc\ bad[A: Make val](): A => A.create()

  // After (narrow to a single concrete type before calling the constructor)
  fun \noalloc\ ok[A: Make val](): (A | None) =>
    iftype A <: ConcreteMake then A.create() else None end
```
