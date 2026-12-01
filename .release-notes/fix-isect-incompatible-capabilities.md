## Reject intersections of incompatible capabilities regardless of member order

The compiler rejects an intersection type whose members have incompatible capabilities, such as `(TQ ref & TM val)`, because no value can safely be both. It checked only the first two members, so with the incompatible member third or later, the type was accepted, and a program could mutate a `val`:

```pony
trait TQ
  fun ref set(n: U64)
trait TO
trait TM
  fun val get(): U64

class C is (TQ & TO & TM)
  var _n: U64 = 0
  fun ref set(n: U64) => _n = n
  fun val get(): U64 => _n

actor Main
  new create(env: Env) =>
    g(recover C end)

  fun g(x: (TQ ref & TO ref & TM val)) =>
    let v: TM val = x
    let r: TQ ref = x
    r.set(42)
```

The compiler now checks every pair of members. It also checks the members of a member that is a type alias of an intersection, such as `QV` in `(QV & TO box)` with `type QV is (TQ ref & TM val)`. The example above now fails with "argument not assignable to parameter", the same error as with `(TQ ref & TM val)`. Parameters, locals, fields and lambda parameters of such a type, values passed to a parameter whose type comes from such a type argument, such as `push` on an `Array[(TQ ref & TO ref & TM val)]`, and match captures of such a type get the errors that a two-member intersection of incompatible capabilities already gets.

A program that compiled before can now behave differently at run time: a generic match pattern such as `(T & U & V)` no longer matches when its type arguments have incompatible capabilities, such as `TQ ref`, `TO ref` and `TM val`. A two-member pattern such as `(T & U)` already didn't match in that case.
