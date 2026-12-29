class Example
  let _x: U32 = 1
  fun example(): U32 =>
    let f = {()(alias' = _x): U32 =>
      let g = {()(alias'): U32 => alias'}
      g()
    }
    f()

class ExampleUpdate
  fun ref update(index: U32, value: U32) => None
  fun ref call() =>
    this(where index = 1
    ) = 2

  fun use_arg(n: U32): U32 =>
    let f = {(): U32 => n + n}
    f()

class First
  fun take(amount: U32): U32 => amount
class Second
  fun take(amount: U32): U32 => amount
class User
  fun shared(obj: (First | Second)): U32 =>
    let p = obj~take()
    p(where amount = 2)

class Versioned[A]
  fun version(arg: U32): U32 => arg
  fun version(arg: U32): U32 iftype A <: U8 => arg

class LiteralArgs
  fun run(a: String, b: U32, n: U32): U32 => n
  fun call() => run(where a = "😀/* '", b = '"', n = 3)

class Local
  fun at(s: String box, offset: ISize = 0): Bool => true
  fun test(x: (Local | String)): Bool => x.at(where s = "abc")

class Bindings
  fun local(): U32 =>
    let first: U32 = 1
    var second: U32 = 2
    let f = {()(first, second): U32 => first + second}
    f()

  fun matched(x: (U32 | None)): U32 =>
    match x
    | let found: U32 =>
      let f = {()(found): U32 => found}
      f()
    else
      0
    end
