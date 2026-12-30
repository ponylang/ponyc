## Stop simplifying viewpoints with unsatisfiable or undecided origins

`ponyc` no longer simplifies a viewpoint whose origin type parameter has unsatisfiable declared constraints or constraints that the compiler cannot prove satisfiable (undecided constraints). It also no longer drops a union or intersection member when dropping that member erases such a viewpoint origin.

Previously, `ponyc` simplified viewpoints on a type parameter `U` with unsatisfiable or undecided constraints (for example, `U: (Key val & Boxed val)` where `Key` and `Boxed` are unrelated classes). It dropped the viewpoint from types such as `U->Foo iso^`, `U->Foo ref`, `U->Foo val`, and `U^->(Foo ref, Foo ref)`, and it dropped members carrying `U->` from unions such as `(U->Foo ref | Any val)` and the inferred union types of `if`/`else` expressions. As a result, `ponyc` accepted invalid automatic constructor recovery, invalid `val` uses of tuple elements viewed through an ephemeral origin, invalid intersection types such as `((U->Foo ref | Any val) & Foo val)`, and clashing inherited trait method signatures. `ponyc` now rejects those programs with a compile error.

For example, the following methods previously compiled and now produce compile errors:

```pony
class Key
class Boxed
class Foo
  new ref create() => None

primitive P
  fun auto_recover[U: (Key val & Boxed val)](): U->Foo ref => Foo
  fun union_drop[U: (Key val & Boxed val)](): (U->Foo ref | Any val) => Foo
  fun synth_union[U: (Key val & Boxed val)](
    cond: Bool, u_foo: U->Foo ref, any_v: Any val)
  =>
    var x = if cond then u_foo else any_v end
    x = Foo
```
