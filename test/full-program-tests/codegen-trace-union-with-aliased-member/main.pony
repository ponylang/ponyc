use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// The garbage collector traces a B held as the U val in a (T iso! | U val),
// because a match can extract a U val there. The program also uses a
// (T tag | U val), first and last in `create`, so that the order in which the
// compiler reaches the two types makes no difference to which trace function
// each type gets. TODO(#7968): hold a class that provides both T and U. Once
// #7968 is fixed, the two union types trace such a class differently, and the
// test fails if they share one trace function.

trait T
  fun t(): U8
trait U
  fun text(): String

class B is U
  let _text: String
  new val create(n: U64) =>
    _text = recover val "payload-" + n.string() end
  fun text(): String => _text

actor Main
  let _held: Array[Any ref] = Array[Any ref]
  var _rounds: USize = 0

  new create(env: Env) =>
    Array[(T tag | U val)].push(B(0))
    var i: U64 = 0
    while i < 500 do
      let a = Array[(T iso! | U val)]
      a.push(B(i))
      _held.push(a)
      i = i + 1
    end
    churn()
    Array[(T tag | U val)].push(B(0))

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
        | let a: Array[(T iso! | U val)] ref =>
          match a.pop()?
          | let u: U val =>
            if u.text() == ("payload-" + i.string()) then good = good + 1 end
          end
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
