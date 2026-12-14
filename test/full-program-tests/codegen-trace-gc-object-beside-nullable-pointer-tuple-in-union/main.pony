use @pony_exitcode[None](code: I32)

// _class and _any each hold a tuple whose first element is a Foo. Their unions
// also have a tuple member whose first element is a NullablePointer[S], and
// that member comes first. S.s and Foo.a have the same offset. The Main
// actor's GC must not trace the Foo as an S. If it does, it marks Foo.a as a
// String, so it doesn't trace the Strings in Foo.a, frees them while the Main
// actor still reaches them, and the Strings that churn allocates reuse their
// memory. _two holds a NullablePointer[T] beside a NullablePointer[S] member.
// If the GC traces the T as an S, it reads T's USize as a String, and the
// program crashes.

primitive Exp
  fun apply(): String val =>
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789abcdefghijklmnopqrstuvwxyz"

struct S
  var n: USize = 0
  var s: String ref = String

struct T
  var s: String ref = String .> append(Exp())
  var n: USize = 0x41414141

class Foo
  var a: Array[String ref] ref = Array[String ref]

  new create() =>
    var i: USize = 0
    while i < 64 do
      a.push(String .> append(Exp()))
      i = i + 1
    end

actor Main
  var _class: ((NullablePointer[S] ref, U32) | (Foo ref, U32) | None) = None
  var _any: ((NullablePointer[S] ref, U32) | (Any ref, U32) | None) = None
  var _two:
    ((NullablePointer[S] ref, U32) | (NullablePointer[T] ref, U32) | None) =
    None

  new create(env: Env) =>
    let f: (Foo ref, U32) = (Foo, 7)
    _class = f
    let a: (Any ref, U32) = (Foo, 7)
    _any = a
    let t: (NullablePointer[T] ref, U32) = (NullablePointer[T](T), 7)
    _two = t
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
    match _class
    | (let f: Foo ref, _) => if not intact(f) then return 1 end
    else
      return 2
    end

    match _any
    | (let f: Foo ref, _) => if not intact(f) then return 3 end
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
