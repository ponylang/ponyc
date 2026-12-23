// For the call on `(P & B)`, the compiler adds forwarding methods for `P`'s
// methods to `D`, whose own methods return other tuples. A call through `C`
// must not convert the result of `D`'s method as if it had the tuple type that
// `P`'s method returns. No call runs the forwarding methods for `any` and
// `none` on a `D`, but the compiler must still be able to make them. One of the
// tuples that `D.any` returns can't convert to `P`'s tuple, and none of those
// that `D.none` returns can. Don't reorder the calls in `create`: the compiler
// must reach `P`'s methods before `C`'s.
class val Foo

trait val P
  fun one(): (Foo, U8)
  fun nested(): ((Foo, U8), U8)
  fun partial(): (Foo, U8) ?
  fun both_partial(): (Foo, U8) ?
  fun any(): (Foo, U8)
  fun none(): (Foo, U8)

trait val B
  fun one(): ((Foo, U8) | (Stringable val, U8))
  fun nested(): (((Foo, U8) | (Stringable val, U8)), U8)
  fun partial(): ((Foo, U8) | (Stringable val, U8)) ?
  fun both_partial(): ((Foo, U8) | (Stringable val, U8)) ?
  fun any(): Any val
  fun none(): Any val

trait val C
  fun one(): (Stringable val, U8)
  fun nested(): ((Stringable val, U8), U8)
  fun partial(): (Stringable val, U8) ?
  fun both_partial(): (Stringable val, U8) ?
  fun any(): Any val
  fun none(): Any val

class val Both is (P & B)
  fun one(): (Foo, U8) => (Foo, 1)
  fun nested(): ((Foo, U8), U8) => ((Foo, 2), 3)
  fun partial(): (Foo, U8) => (Foo, 4)
  fun both_partial(): (Foo, U8) ? => if false then error end; (Foo, 13)
  fun any(): (Foo, U8) => (Foo, 11)
  fun none(): (Foo, U8) => (Foo, 14)

class val D is (B & C)
  let _bool: Bool

  new val create(bool: Bool) => _bool = bool

  fun one(): ((U16, U8) | (Bool, U8)) =>
    if _bool then (true, 5) else (U16(777), 6) end

  fun nested(): (((U16, U8) | (Bool, U8)), U8) =>
    if _bool then ((true, 7), 8) else ((U16(777), 9), 10) end

  fun partial(): ((U16, U8) | (Bool, U8)) => one()

  fun both_partial(): ((U16, U8) | (Bool, U8)) ? =>
    if _bool then (true, 15) else error end

  fun any(): ((Foo, F32) | (Foo, U8)) =>
    if _bool then (Foo, F32(2.5)) else (Foo, U8(12)) end

  fun none(): ((Foo, F32) | (Foo, F64)) =>
    if _bool then (Foo, F32(3.5)) else (Foo, F64(4.5)) end

  fun val print(out: OutStream) => Print(this, out)

primitive Print
  fun apply(c: C, out: OutStream) =>
    (let a, let b) = c.one()
    out.print(a.string() + " " + b.string())
    ((let d, let e), let f) = c.nested()
    out.print(d.string() + " " + e.string() + " " + f.string())

    try
      (let g, let h) = c.partial()?
      out.print(g.string() + " " + h.string())
    end

    try
      (let g, let h) = c.both_partial()?
      out.print(g.string() + " " + h.string())
    else
      out.print("error")
    end

    match c.any()
    | (_, let i: F32) => out.print("F32 " + i.string())
    | (_, let i: U8) => out.print("U8 " + i.string())
    end

    match c.none()
    | (_, let i: F32) => out.print("F32 " + i.string())
    | (_, let i: F64) => out.print("F64 " + i.string())
    end

actor Main
  new create(env: Env) =>
    first(Both, env.out)
    second(env.out)

  fun first(x: (P & B), out: OutStream) =>
    out.print(x.one()._2.string())
    out.print(x.nested()._2.string())
    try out.print(x.partial()?._2.string()) end
    try out.print(x.both_partial()?._2.string()) end
    out.print(x.any()._2.string())
    out.print(x.none()._2.string())

  fun second(out: OutStream) =>
    D(true).print(out)
    D(false).print(out)
