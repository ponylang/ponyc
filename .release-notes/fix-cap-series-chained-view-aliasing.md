## Fix soundness bug when aliasing occurs between chained viewpoint adaptations

Previously, the compiler dropped intermediate aliasing when it adapted an aliased viewpoint-adapted type through a second viewpoint (for example, through `type Aliased[X: Any #any] is X!` or `type IsoStr is iso->String ref` used as `IsoStr!`). The compiler also dropped aliasing when adapting an aliased member of a type-parameter constraint union through a viewpoint. As a result, the compiler could adapt a `tag` reference into a mutable `iso`, so a program could mutate an immutable `val` value at run time.

The compiler now preserves aliasing and ephemerality across chained viewpoint adaptations and constraint unions. The compiler now rejects programs that previously compiled only because of the dropped aliasing.
