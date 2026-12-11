use @pony_exitcode[None](code: I32)

// The tuple's first element is a union of a tuple and U32, and here it holds a
// U32, which is stored as a tagged pointer rather than as a boxed object on
// platforms that tag it. The Main actor's GC traces the element as a possible
// boxed tuple, so the GC must check for a tagged pointer before reading a
// descriptor pointer through that pointer. Otherwise, the program crashes.

actor Main
  var _held: ((((String val, USize) | U32), U8) | None) = None

  new create(env: Env) =>
    let e: ((String val, USize) | U32) = U32(0x12345678)
    let t: (((String val, USize) | U32), U8) = (e, 7)
    _held = t
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 50 then
      churn(n + 1)
    else
      match _held
      | (let x: U32, let k: U8) =>
        @pony_exitcode(if x == 0x12345678 then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
