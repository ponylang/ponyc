use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps (Local, A ref) tuples in a ((Local, A ref) | (Remote, A tag)).
// The Local element tells the two members apart, so a match can take the A
// out as box and read its field, and the garbage collector has to keep that
// field alive.

primitive Local
primitive Remote

class A
  let text: String
  new create(n: U64) => text = recover val "payload-" + n.string() end

actor Main
  let _held: Array[((Local, A ref) | (Remote, A tag))] =
    Array[((Local, A ref) | (Remote, A tag))]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _held.push((Local, A(i)))
      i = i + 1
    end
    churn()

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
    for v in _held.values() do
      match v
      | (Local, let a: A box) =>
        if a.text == ("payload-" + i.string()) then good = good + 1 end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
