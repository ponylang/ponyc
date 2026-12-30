## Fix automatic constructor recovery for type parameters

Automatic constructor recovery now applies to direct constructor calls on constructable type parameters (such as `A.create()` and `a.create()` on a value `a` of type `A`). It also applies when the target type reduces to a single type parameter with one concrete capability (`iso`, `trn`, or `val`), whether from an explicit capability, a declared constraint, an active `iftype` narrowing, or a simplified viewpoint. Both cases work in calls to bare functions and bare lambdas that take `Pointer[None]`.

Previously, callers writing generic factories had to wrap constructor calls in an explicit `recover` even when the target had a single capability and the constructor arguments were safe for automatic recovery:

```pony
interface Make
  new ref create()

primitive Factory
  fun make_val[A: Make #read](): A val =>
    A.create()

  fun make_narrowed[A: Make #read](fallback: A): A =>
    iftype A <: Make val then
      A.create()
    else
      fallback
    end
```
