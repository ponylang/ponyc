use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// The garbage collector doesn't trace the fields of an X iso!, which is an X
// tag, so Cell[X iso!] and Cell[X iso] need separate trace functions. If they
// share one, what a live X holds is freed.

class X
  let text: String
  new iso create(n: U64) => text = recover val "payload-" + n.string() end

class Cell[A]
  let a: A
  new create(a': A) => a = consume a'

class Make[A]
  fun apply(a: A!): Cell[A!] => Cell[A!](a)

actor Main
  let _held: Array[Any ref] = Array[Any ref]
  var _rounds: USize = 0

  new create(env: Env) =>
    Make[X iso](X(0))
    var i: U64 = 0
    while i < 500 do
      _held.push(Cell[X iso](X(i)))
      i = i + 1
    end
    churn()

    // Use the other type first and last in this method, so that the order in
    // which the compiler reaches the types makes no difference.
    Make[X iso](X(0))

  be churn() =>
    let junk = Array[String]
    var i: U64 = 0
    while i < 20000 do
      junk.push(recover val "garbage-" + i.string() end)
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    _rounds = _rounds + 1
    if _rounds < 5 then churn() else check() end

  be check() =>
    var good: USize = 0
    var i: U64 = 0
    for h in _held.values() do
      match h
      | let c: Cell[X iso] ref =>
        if c.a.text == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
