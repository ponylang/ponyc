use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Each Pair holds one boxed (E, U64) tuple twice: first in a field held as
// (Any tag | NoSup ref), whose holder trace walks the box with the opaque
// mode, and then in a slot of an Array[Any val], whose trace walks the box
// with the immutable mode. E is a val with a String field. Only the
// immutable walk marks the String, so the array's walk has to run even though
// the holder's walk of the same box ran first in the same mark. NoSup is a
// \nosupertype\ class, so the field's type doesn't fold into Any tag.

class \nosupertype\ NoSup

class val E
  let text: String
  new val create(n: U64) => text = recover val "payload-" + n.string() end

class Pair
  var tagged: (Any tag | NoSup ref)
  let slots: Array[Any val] = Array[Any val]

  new create(t: Any val) =>
    tagged = t
    slots.push(t)

actor Main
  let _pairs: Array[Pair] = Array[Pair]
  var _rounds: USize = 0

  new create(env: Env) =>
    var i: U64 = 0
    while i < 500 do
      _pairs.push(Pair((E(i), i)))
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
    for p in _pairs.values() do
      try
        match p.slots(0)?
        | (let e: E, let n: U64) =>
          if (n == i) and (e.text == ("payload-" + i.string())) then
            good = good + 1
          end
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
