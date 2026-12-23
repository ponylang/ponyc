interface _LiteralRunner
  fun box run(x: U32 val): U32 val

class _LiteralCode
  """
  The compiler moves the code of literals to the end of the file.
  """
  fun box make(p: U32 val): _LiteralRunner ref =>
    let outer = p + 1
    object ref is _LiteralRunner
      let written: U32 = 3
      fun run(x: U32): U32 =>
        let inner = x + outer
        let nested = {(): U32 val => outer + x }
        inner + nested() + written
    end

  fun box listed(p: U32 val): U32 val =>
    let f =
      {(x: U32 val)(p, q = p + 1): U32 val =>
        let deep = x + p
        deep + q
      }
    f(1)

  fun box twice(p: U32 val): U32 val =>
    let f = {(): {(): U32 val} val => {()(p): U32 val => p } }
    f()()

  fun box after(): U32 val =>
    let last = U32(9)
    last
