## Fix viewpoints such as `box->A` letting a `val` or `iso` hold mutable data

`ponyc` treated a viewpoint such as `box->A` or `trn->A`, where `A` is a type parameter whose capability set is `#any` or `#alias`, as sendable, for example inside a `recover` block. A `val` could then hold a `box` alias to an object that other code can still change through a `ref` alias:

```pony
class X
  var v: U8 = 0

class P
  fun box f[A: Any #any](x: box->A): Array[box->A] val =>
    recover val
      let a = Array[box->A]
      a.push(x)
      a
    end

actor Main
  new create(env: Env) =>
    let xr: X ref = X
    let shared: Array[X box] val = P.f[X ref](xr)
    xr.v = 42
```

When `A` is `X ref`, `box->A` is `X box`, and `X box` isn't sendable. `ponyc` now checks a viewpoint against every capability the viewpoint can give. This includes nested viewpoints such as `box->box->A`. Inside the `recover` block, `x` is now only a `tag`, and `a.push(x)` fails to compile. The same check applies wherever a type has to be sendable, so a `box->A` or `trn->A` parameter of a behaviour, an actor constructor, or a `new iso`, `new trn` or `new val` constructor is now rejected too.

Auto-recovery and field writes had the same problem, even without a type parameter. In `fun box f(y: this->X box)`, `y` is `X box` when code calls `f` on a `ref`. But `ponyc` auto-recovered `a` for `a.push(y)` on an `a: Array[X box] iso`, and it accepted `h.f = y` for an `h` that is `iso`. `ponyc` now checks every capability the viewpoint can give there too, so neither compiles. A constructor call that recovers to `val` or `iso` with an argument such as `x: box->A` no longer compiles either. Neither does a call on an `iso` receiver that returns a `box->A` alias into it.

A viewpoint that is sendable for every capability it can give, such as `val->A`, or `box->A` with `A: Any #share`, is still sendable.
