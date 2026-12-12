use @pony_exitcode[None](code: I32)

// The tuple's first element is a union of a tuple and U64, and here it holds a
// boxed U64. Main's GC has to keep that box alive, though the union's only
// member other than the tuple is a machine word. If it doesn't, the GC frees
// the box while Main still holds it, and the objects that churn allocates
// reuse its memory.

class C
  var x: U64

  new create(x': U64) =>
    x = x'

actor Main
  var _held: ((((U8, U8) | U64), U8) | None) = None
  var _keep: Array[C] = Array[C]

  new create(env: Env) =>
    let e: ((U8, U8) | U64) = U64(0x0123456789ABCDEF)
    let t: (((U8, U8) | U64), U8) = (e, 7)
    _held = t
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let a: Array[Any val] = Array[Any val](8)
      a.push(U64(0xFFFFFFFFFFFFFFFF))
      a.push(U64(0xFFFFFFFFFFFFFFFE))
      _keep.push(C(0xAAAAAAAAAAAAAAAA))
      i = i + 1
    end
    if _keep.size() > 20000 then _keep = Array[C] end

    if n < 200 then
      churn(n + 1)
    else
      match _held
      | (let x: U64, let k: U8) =>
        @pony_exitcode(if x == 0x0123456789ABCDEF then 0 else 1 end)
      else
        @pony_exitcode(2)
      end
    end
