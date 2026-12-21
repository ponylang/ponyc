use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps 500 distinct boxed tuples in an Array[(Foo tag | Any val)]: 250
// of (Any val, U64), whose first element is an E held as Any val, and 250 of
// (U64, (E, U64)), whose second element is an inline tuple. Only the Array's
// element trace, which walks each box's elements with the code that
// TupleWalkFields has for the box's type, keeps each E and the String in its
// field alive across Main's garbage collections. The inline tuple follows the
// U64, so the walk must trace it at its own offset in the box.

class Foo

class val E
  let text: String

  new val create(n: U64) => text = recover val "payload-" + n.string() end

actor Main
  let _held: Array[(Foo tag | Any val)] = Array[(Foo tag | Any val)]
  var _rounds: USize = 0

  new create(env: Env) =>
    _held.push(Foo)
    var i: U64 = 0
    while i < 500 do
      if (i % 2) == 0 then
        let e: Any val = E(i)
        _held.push((e, i))
      else
        _held.push((i + 2, (E(i), i + 1)))
      end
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
      match h
      | let _: Foo tag => None
      | (let n: U64, (let e: E, let m: U64)) =>
        if ((i % 2) == 1) and (m == (i + 1)) and (n == (i + 2)) and
          (e.text == ("payload-" + i.string()))
        then
          good = good + 1
        end
        i = i + 1
      | (let a: Any val, let n: U64) =>
        match a
        | let e: E =>
          if ((i % 2) == 0) and (n == i) and
            (e.text == ("payload-" + i.string()))
          then
            good = good + 1
          end
        end
        i = i + 1
      end
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
