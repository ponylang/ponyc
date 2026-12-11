use @pony_exitcode[None](code: I32)

// _held holds a (S ref, U32), so the first element is a struct, which has no
// object header. Main's GC traces _held as each tuple member of the union,
// including ((String val, USize), U32), whose first element can be a boxed
// tuple. The GC must not read the struct as if it were a boxed tuple. If the
// GC does, it loads a descriptor pointer from the struct's first field, and
// the program crashes.

struct S
  var a: USize = 0x41414141
  var b: USize = 0x42424242

actor Main
  var _held: (((String val, USize), U32) | (S ref, U32) | None) = None

  new create(env: Env) =>
    let t: (S ref, U32) = (S, 7)
    _held = t
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 50 then churn(n + 1) end
