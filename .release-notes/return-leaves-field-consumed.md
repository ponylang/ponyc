## Reject `return`, `break`, and `continue` that leave a field consumed

The compiler accepted a `return` inside the right side of an assignment that consumes a `var` field, after the `consume` and before the assignment writes the field back. The field stayed consumed in an object that can outlive the method, so a program could hold two `iso` references to the same object. This applied to a field of `this` in a `fun` or `be`, to a field reached through a field of `this`, and to a field reached through a parameter or a local, in any method. It also applied when the `return` ran a `try ... then` clause that consumed the field. A `then` clause that reassigned the field afterward did not make the `return` safe: the clause runs while the field is consumed, and it can assign a different object to `x` in `x.f` before it writes `x.f`. A `break` or `continue` had the same problem when the field was reached through a local declared inside the loop, including a `for` loop's variable, because that local can refer to an object that outlives the loop.

The compiler now rejects a `return`, `break`, or `continue` that leaves the assignment while the field is consumed, including when a `try ... then` clause that the jump runs consumes the field or reassigns it afterward. The compiler doesn't track what a local refers to, so it rejects this for a field reached through any local, even one that holds a new object. The one exception is a field of an object literal inside that literal's own field initialisers: a jump there leaves before the literal exists.

Before, this compiled:

```pony
class Holder
  var s: String iso = recover iso String end

actor Stealer
  be take(s: String iso) => None

primitive Leak
  fun apply(h: Holder, st: Stealer, c: Bool) =>
    h.s = (st.take(consume h.s); if c then return end; recover iso String end)
```

Now it fails with `this return leaves the assignment to 'h.s' while 'h.s' is consumed`. Finish the assignment before the jump:

```pony
primitive NoLeak
  fun apply(h: Holder, st: Stealer, c: Bool) =>
    h.s = (st.take(consume h.s); recover iso String end)
    if c then return end
```
