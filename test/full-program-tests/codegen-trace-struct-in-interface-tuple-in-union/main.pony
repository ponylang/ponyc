// _struct and _pointer hold tuples whose first element is a struct, an S and
// a Pointer[U8], which have no object header. The Main actor's GC
// traces them as each tuple member of their unions, including
// (Any val, U32), whose first element is an object. The GC must not read a
// struct as if it were an object. If the GC does, it loads a descriptor
// pointer from the struct's first field or pointed-to memory, and the program
// crashes.

struct S
  var a: USize = 0x41414141
  var b: USize = 0x42424242

actor Main
  var _struct: ((Any val, U32) | (S ref, U32) | None) = None
  var _pointer: ((Any val, U32) | (Pointer[U8] tag, U32) | None) = None
  let _keep: Array[U8] val

  new create(env: Env) =>
    let a: Array[U8] val = recover val Array[U8].init(0x41, 64) end
    _keep = a
    let t: (S ref, U32) = (S, 7)
    _struct = t
    let p: (Pointer[U8] tag, U32) = (a.cpointer(), 7)
    _pointer = p
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 50 then churn(n + 1) end
