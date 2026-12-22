// The parameter of T.f is a pointer to a boxed tuple, and the parameter of C.f
// is a tuple. Each member of the union is a subtype of C.f's parameter, so a
// call through T has to unbox the tuple and run C.f.
trait val T
  fun f(x: ((U8, U8) | (U8, U16))): U32

class val C is T
  fun f(x: (U8, (U8 | U16))): U32 =>
    x._1.u32() + match x._2
    | let n: U8 => n.u32()
    | let n: U16 => n.u32()
    end

actor Main
  new create(env: Env) =>
    let t: T = C
    if (t.f((U8(1), U8(2))) == 3) and (t.f((U8(1), U16(300))) == 301) then
      env.exitcode(1)
    end
