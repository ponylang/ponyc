use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// C provides both T and U. A match can take a C box out of a (T ref | U val),
// because a ref and a val are both a box, and read C's field. So the garbage
// collector has to trace a C held there and keep its field alive.

trait T
  fun t(): U8 => 0
trait U
  fun u(): U8 => 0

class C is (T & U)
  let _text: String
  new create(n: U64) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

actor Main
  let _held: Array[Any ref] = Array[Any ref]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      let a = Array[(T ref | U val)]
      a.push(C(i))
      _held.push(a)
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
    for h in _held.values() do
      try
        match h
        | let a: Array[(T ref | U val)] ref =>
          match a(0)?
          | let c: C box =>
            if c.text() == ("payload-" + i.string()) then good = good + 1 end
          end
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
