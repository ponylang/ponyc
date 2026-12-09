## Fix a guard's narrowing not reaching an `iftype`, object literal, or lambda in a default argument

A guarded method's default arguments are used only where its `iftype` guard holds. A plain default could already use the guard's narrowing: under `iftype A <: Bar`, a default of `NeedBar[A].size()` compiled. An `iftype`, object literal, or lambda in a default could not, so programs like this one were rejected with "type argument is outside its constraint":

```pony
trait val Bar

class NeedBar[T: Bar val]
  new create() => None
  fun size(): USize => 1

class C[A: Any val]
  fun f(x: {(): USize} val = {(): USize => NeedBar[A].size()}): USize
    iftype A <: Bar
  =>
    x()
  fun f(x: {(): USize} val = {(): USize => 0}): USize => 100
```

These programs now compile. The guard's narrowing applies in the guarded method's defaults as it does in its body. So an `iftype` in a default whose capability conflicts with the guard's is now an error, as it is in the body. This program is now rejected with "type parameter constraint has no valid capability":

```pony
trait val Bar
trait Qux

class D[A: Any #read]
  fun g(y: U8 = iftype A <: Qux ref then 1 else 2 end): U8
    iftype A <: Bar val
  =>
    y
  fun g(y: U8 = 2): U8 => y
```

Under the guard, `A` is a `val`, so it is never a `Qux ref`, and the `iftype` always gives its `else` value. Use that value as the default:

```pony
  fun g(y: U8 = 2): U8
    iftype A <: Bar val
  =>
    y
```
