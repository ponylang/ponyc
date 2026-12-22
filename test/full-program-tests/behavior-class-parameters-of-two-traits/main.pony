// `Foo` and `Bar` have their fields in opposite orders, so tracing one of them
// as the other reads a number as a pointer, whichever one it is.
class Foo
  let n: U64 = 0x4141414141414141
  let s: String ref = String .> append("foo")

class Bar
  let s: String ref = String .> append("bar")
  let n: U64 = 0x4242424242424242

trait tag T1
  be f(a: Foo iso)

trait tag T2
  be f(a: Bar iso)

actor A is (T1 & T2)
  let _out: OutStream
  var _count: U64 = 0
  new create(out: OutStream) => _out = out
  be f(a: (Foo iso | Bar iso)) =>
    match consume a
    | let x: Foo iso => _count = _count + x.s.size().u64()
    | let x: Bar iso => _count = _count + x.s.size().u64()
    end
    if _count == 600 then _out.print("done") end

actor Main
  new create(env: Env) =>
    let a = A(env.out)
    let t1: T1 = a
    let t2: T2 = a
    var i: U32 = 0
    while i < 100 do
      t1.f(recover Foo end)
      t2.f(recover Bar end)
      i = i + 1
    end
