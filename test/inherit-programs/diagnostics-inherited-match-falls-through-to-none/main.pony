// f() is checked once, in Foo, where A can be U8. For C, A is String, so the
// U8 case never matches and the match falls through to None; expects none.
trait Foo[A: (U8 val | String val)]
  fun f(x: A): (String | None) =>
    match x
    | let u: U8 => "u"
    end

class C is Foo[String]
  new create() => None

actor Main
  new create(env: Env) =>
    match C.f("x")
    | None => env.out.print("none")
    | let s: String => env.out.print("str " + s)
    end
