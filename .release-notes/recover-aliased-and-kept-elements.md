## Fix `recover` letting code mutate a `val`

Three bugs in `recover` let code mutate a `val`.

`recover` treated an aliased `trn!` as a `trn`, not as the `box` that it is. A `val` can be bound to a `trn!`, so `recover iso` could make an `iso` from that `val`:

```pony
actor Main
  new create(env: Env) =>
    let v: String val = recover val String .> append("immutable") end
    let m: String iso = recover iso
      let b: String trn! = v
      b
    end
    m.append("-MUTATED")
    env.out.print("v=" + v)
```

This printed `v=immutable-MUTATED`. `recover` now uses the capability of the alias. A `recover iso`, `recover trn` or `recover ref` on a `trn!` is now a compile error, and a `recover` with no capability turns a `trn!` into a `val`, not an `iso`. A local bound to a `trn` without a type annotation is a `trn!`, so this can change the type of a `recover` even where the code never writes `trn!`. For the same reason, `recover iso` on an `iso!`, which is a `tag`, is now a compile error too.

A `recover` that returns a tuple can lift at most one element to `iso` or `trn`. `recover trn` didn't count an element that was already `trn`, so it could return a `trn` object beside the `trn` object in one of its fields:

```pony
class D
  var s: String ref = String

class A
  var f: D trn = recover trn D end

actor Main
  new create(env: Env) =>
    let p: (A trn, D trn) = recover trn
      let a: A ref = A
      (a, a.f)
    end
    (let at: A trn, let dt: D trn) = consume p
    let av: A val = consume at
    let dv: D val = av.f
    dt.s.append("mutated")
    env.out.print("av.f.s=" + dv.s)
```

This printed `av.f.s=mutated`. It is now a compile error.

A `recover` with no capability that returns a tuple also kept some elements as they were while it lifted another element to `val` or `iso`. The kept element could be a type parameter with an `#alias` or `#any` capability, such as `T!`, or a viewpoint such as `box->T!`. With a `ref` type argument, the kept element could be a `ref` or `box` alias of an object that the lifted element holds:

```pony
class Wrapper[T: Any #any]
  var inner: T!
  new ref create(t: T!) => inner = t

primitive P
  fun bad[T: Any #any](make_t: {(): T^} val): (Wrapper[T] val, T!) =>
    recover
      let t: T = make_t()
      let a: T! = t
      let w: Wrapper[T] box = Wrapper[T](a)
      (w, a)
    end

actor Main
  new create(env: Env) =>
    (let w: Wrapper[String ref] val, let m: String ref) =
      P.bad[String ref]({(): String ref => String .> append("immutable")} val)
    let v: String val = w.inner
    env.out.print("before=" + v)
    m.append("-MUTATED")
    env.out.print("after=" + v)
```

This printed `before=immutable` and then `after=immutable-MUTATED`. `ponyc` now rejects a tuple like this. When the two values are unrelated, recover the lifted element in its own `recover` and build the tuple outside it.

In the other direction, `recover` now accepts a sendable viewpoint element, such as `val->T`, beside a lifted element, whatever `T` is. Before, it rejected some of these, for example when `T` was a `ref` type.
