use @pony_triggergc[None](ctx: Pointer[None])
use @pony_ctx[Pointer[None]]()

// Next and Alt have the same methods, so Box[Next[A, B]] and Box[Alt[A, B]] are
// one type. The type checker finds that for type parameters. If the compiler
// treats them as two types when it has the real ones, a match takes the wrong
// case, an actor runs the wrong behavior, or the text that Holder keeps is
// garbage collected.

interface val Next[Q: Any val, R: Any val]
  fun first[X: Any val](): Next[X, R]
  fun swap(): Next[R, Q]
  fun name(): String

interface val Alt[Q: Any val, R: Any val]
  fun first[X: Any val](): Alt[X, R]
  fun swap(): Alt[R, Q]
  fun name(): String

class Box[T]
  let text: String ref = String.>append("the text")

class Other

actor Act[T]
  let _out: OutStream
  new create(out: OutStream) => _out = out
  be hello(s: String) => _out.print("hello " + s)
  be other(s: String, n: U64) => _out.print("other " + s + n.string())

actor Holder[A: Any val, B: Any val]
  let _out: OutStream
  let _box: (Box[Next[A, B]] | Other tag)

  new create(out: OutStream) =>
    _out = out
    _box = Box[Alt[A, B]]
    let b = Act[Alt[A, B]](out)
    b.other("one", 1)
    let c: Act[Next[A, B]] = b
    c.hello("two")
    next(100)

  be next(n: USize) =>
    @pony_triggergc(@pony_ctx())
    let junk = Array[String ref]
    var i: USize = 0
    while i < 1000 do
      junk.push(String.>append("xxxxxxxx"))
      i = i + 1
    end

    if n > 0 then
      next(n - 1)
    else
      match \exhaustive\ _box
      | let b: Box[Next[A, B]] => _out.print("box: " + b.text.clone())
      | let o: Other tag => _out.print("other")
      end
    end

actor Main
  new create(env: Env) =>
    Holder[U8, String](env.out)
