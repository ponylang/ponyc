use @pony_exitcode[None](code: I32)
use @memcmp[I32](a: Pointer[U8] tag, b: Pointer[U8] tag, n: USize)

// Each field holds a tuple whose first element is a struct, and only that
// tuple reaches the struct. The Main actor's GC must trace each struct by its
// own type: an S, a T, or the String memory behind a Pointer[U8]. If it skips
// the S or the Pointer[U8], it frees memory the Main actor still reaches, and
// the Strings that churn allocates reuse it. If it traces the T in _two as an
// S, it reads T's USize as a String, and the program crashes. A match can't
// take a struct out of a union, so check doesn't read _two. _reordered holds a
// G[(None | String val)] where its type says G[(String val | None)]: the same
// type, but each has its own descriptor, and the GC must trace either.

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct S
  var s: String ref = String .> append(Exp())

struct G[A]
  var s: String ref = String .> append(Exp())

struct T
  var n: USize = 0x41414141
  var s: String ref = String .> append(Exp())

actor Main
  var _struct: ((S ref, U32) | None) = None
  var _pointer: ((Pointer[U8] tag, U32) | None) = None
  var _two: ((S ref, U32) | (T ref, U32) | None) = None
  var _reordered: ((G[(String val | None)] ref, U32) | None) = None

  new create(env: Env) =>
    let s: (S ref, U32) = (S, 7)
    _struct = s
    let str = String(256) .> append(Exp())
    let p: (Pointer[U8] tag, U32) = (str.cpointer(), 7)
    _pointer = p
    let t: (T ref, U32) = (T, 7)
    _two = t
    let g: (G[(None | String val)] ref, U32) = (G[(None | String val)], 7)
    _reordered = g
    churn(0)

  be churn(n: USize) =>
    var i: USize = 0
    while i < 2000 do
      let s = String(256)
      s.append("zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz")
      i = i + 1
    end

    if n < 200 then
      churn(n + 1)
    else
      @pony_exitcode(check())
    end

  fun ref check(): I32 =>
    let e = Exp()

    match _struct
    | (let s: S ref, _) => if s.s != e then return 1 end
    else
      return 2
    end

    match _pointer
    | (let p: Pointer[U8] tag, _) =>
      if @memcmp(p, e.cpointer(), e.size()) != 0 then return 3 end
    else
      return 4
    end

    match _reordered
    | (let g: G[(String val | None)] ref, _) => if g.s != e then return 5 end
    else
      return 6
    end

    0
