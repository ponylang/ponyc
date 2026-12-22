class Foo
  let n: U64
  new create(n': U64) => n = n'

trait tag TFun
  fun tag f(a: Foo iso)

trait tag TBe
  be f(a: Foo iso)

// The compiler gives `A` a forwarding method for each trait. Only the one for
// `TBe` can receive messages.
actor A is (TFun & TBe)
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be f(a: Foo val) => _out.print(a.n.string())

actor Main
  new create(env: Env) =>
    let a = A(env.out)
    let x: TFun = a
    let y: TBe = a
    x.f(recover Foo(1) end)
    y.f(recover Foo(2) end)
