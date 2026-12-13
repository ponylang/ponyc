use @pony_exitcode[None](code: I32)

// _element holds a tuple whose first element is a Foo, where the element's
// type is a union with the struct S as its first member. _field holds a Foo,
// where its type is such a union, and the GC traces that union by each of its
// members, because they have different capabilities. S.s and Foo.a have the
// same offset. No struct value can be in a union, so the Main actor's GC must
// not trace either Foo as an S. If it does, it marks Foo.a as a String, so it
// doesn't trace the Strings in Foo.a, frees them while the Main actor still
// reaches them, and the Strings that churn allocates reuse their memory.

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct S
  var n: USize = 0
  var s: String ref = String

class Foo
  var a: Array[String ref] ref = Array[String ref]

  new create() =>
    var i: USize = 0
    while i < 64 do
      a.push(String .> append(Exp()))
      i = i + 1
    end

actor Main
  var _element: (((S ref | Foo ref), U32) | None) = None
  var _field: (S ref | Foo ref | String val | None) = None

  new create(env: Env) =>
    let f: (Foo ref, U32) = (Foo, 7)
    _element = f
    _field = Foo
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
    match _element
    | (let f: Foo ref, _) => if not intact(f) then return 1 end
    else
      return 2
    end

    match _field
    | let f: Foo ref => if not intact(f) then return 3 end
    else
      return 4
    end

    0

  fun intact(f: Foo box): Bool =>
    let e = Exp()

    for s in f.a.values() do
      if s != e then return false end
    end

    true
