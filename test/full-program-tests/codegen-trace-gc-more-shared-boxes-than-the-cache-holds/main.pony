use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()
use @pony_exitcode[None](code: I32)

// Main keeps 32 boxed (E, U64) tuples in an Array[Any val], each in 40 slots,
// interleaved, so one mark reaches every box many times with other boxes in
// between. That is more boxes than the runtime's (box, key) cache holds
// (PONY_BOX_CACHE_SIZE in src/libponyrt/sched/scheduler.h), so a mark walks
// some boxes again. Every box's elements, and the String in each E's field,
// have to stay alive across Main's garbage collections.

class val E
  let text: String

  new val create(n: U64) => text = recover val "payload-" + n.string() end

actor Main
  let _slots: Array[Any val] = Array[Any val]
  var _rounds: USize = 0

  new create(env: Env) =>
    let boxes = Array[Any val]
    var b: U64 = 0
    while b < 32 do
      boxes.push((E(b), b))
      b = b + 1
    end
    var i: USize = 0
    while i < (32 * 40) do
      try _slots.push(boxes(i % 32)?) end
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
    var i: USize = 0
    for h in _slots.values() do
      match h
      | (let e: E, let n: U64) =>
        if (n == (i % 32).u64()) and (e.text == ("payload-" + n.string()))
        then
          good = good + 1
        end
      end
      i = i + 1
    end
    @pony_exitcode(if good == (32 * 40) then 1 else 2 end)
