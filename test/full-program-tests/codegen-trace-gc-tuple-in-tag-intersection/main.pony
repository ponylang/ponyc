use @pony_exitcode[None](code: I32)
use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Main holds boxed ((U64 | None), U8) tuples only through
// (Any tag & Marker tag). Each U64 is a box of its own, so the tuple's slot is
// the only reference to it. Main's GC has to keep the tuple and the U64 alive
// through the tag intersection. If it doesn't, the U64s that churn allocates
// reuse their memory, and `is` no longer finds the same element values.

interface tag Marker

primitive Make
  fun apply(): (Any tag & Marker tag) =>
    let n: (U64 | None) = U64(0x1122334455667788)
    (n, U8(3))

actor Main
  let _held: Array[(Any tag & Marker tag)] = Array[(Any tag & Marker tag)]
  var _last: (U64 | None) = None

  new create(env: Env) =>
    var i: USize = 0
    while i < 500 do
      _held.push(Make())
      i = i + 1
    end
    churn(10)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 50000 do
      _last = U64(0x4141414141414141) + i.u64()
      i = i + 1
    end
    @pony_triggergc(@pony_ctx())
    if n > 0 then churn(n - 1) else check() end

  be check() =>
    let expected = Make()
    var good: USize = 0
    for h in _held.values() do
      if h is expected then good = good + 1 end
    end
    @pony_exitcode(if good == 500 then 1 else 2 end)
