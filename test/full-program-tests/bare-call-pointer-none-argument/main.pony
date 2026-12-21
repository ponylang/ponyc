// A bare function or bare lambda with a `Pointer[None]` parameter gets the
// address that the caller passed, whatever the pointer's type argument is.

type Address is @{(Pointer[None] tag): USize}

class Holder
  let _p: Pointer[U8] tag

  new create(p: Pointer[U8] tag) => _p = p

  fun field(f: Address): USize => f(_p)

class ByIftype[A: Any #read]
  new create() => None

  fun lambda(p: Pointer[U8] tag, q: Pointer[U16] tag, f: Address): USize =>
    f(iftype A <: U8 then p else q end)

  fun function(p: Pointer[U8] tag, q: Pointer[U16] tag, r: Pointer[None] tag)
    : USize
  =>
    Main.address(where n = 0,
      p = iftype A <: U8 then p elseif A <: U16 then q else r end)

actor Main
  new create(env: Env) =>
    let bytes: Array[U8] val = [1; 2; 3]
    let words: Array[U16] val = [4; 5; 6]
    let nones: Array[None] val = [None; None]
    let p = bytes.cpointer()
    let q = words.cpointer()
    let r = nones.cpointer()
    let f: Address = @{(p: Pointer[None] tag): USize => p.usize()}

    env.out.print("distinct " +
      ((p.usize() != q.usize()) and (q.usize() != r.usize()) and
        (p.usize() != r.usize())).string())

    env.out.print("lambda " + (f(p) == p.usize()).string())
    env.out.print("function " + (address(0, q) == q.usize()).string())
    env.out.print("field " + (Holder(p).field(f) == p.usize()).string())

    env.out.print("lambda then " +
      (ByIftype[U8].lambda(p, q, f) == p.usize()).string())
    env.out.print("lambda else " +
      (ByIftype[U32].lambda(p, q, f) == q.usize()).string())
    env.out.print("function then " +
      (ByIftype[U8].function(p, q, r) == p.usize()).string())
    env.out.print("function elseif " +
      (ByIftype[U16].function(p, q, r) == q.usize()).string())
    env.out.print("function else " +
      (ByIftype[U32].function(p, q, r) == r.usize()).string())

  fun @address(n: U8, p: Pointer[None] tag): USize => p.usize()
