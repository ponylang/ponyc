class Foo
  var v: U64 = 0

trait T1
  fun ref f(a: Foo, b: Foo, n: U8): U64

trait T2
  fun ref f(a: Foo iso, b: Foo iso, n: U8): U64

// `C.f` takes `n` as an `Any val` and the traits declare it as a `U8`, so a
// call through either trait goes through a forwarding method.
class C is (T1 & T2)
  fun ref f(a: Foo, b: Foo, n: Any val): U64 =>
    a.v = 1
    b.v = 2
    a.v

actor Main
  new create(env: Env) =>
    let c: C ref = C
    let t1: T1 ref = c
    let t2: T2 ref = c
    let x: Foo ref = Foo
    env.out.print(t1.f(x, x, 1).string())
    env.out.print(t2.f(recover Foo end, recover Foo end, 1).string())
