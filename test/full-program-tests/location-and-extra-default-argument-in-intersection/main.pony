// The location comes from the call, and the default of y from the class.
trait val T
  fun f(x: String, y: U8 = 0): String

trait val V
  fun f(x: SourceLoc = __loc): String

class val K is (T & V)
  new val create() => None
  fun f(x: (String | SourceLoc) = __loc, y: U8 = 5): String =>
    (match x
    | let s: String => s
    | let l: SourceLoc => "line " + l.line().string()
    end) + " " + y.string()

primitive P
  fun a(u: (T & V)): String => let g = u~f(); g() + ", " + g("s") + ", " + u.f()
  fun b(u: (V & T)): String => let g = u~f(); g() + ", " + g("s") + ", " + u.f()

actor Main
  new create(env: Env) =>
    env.out.print(P.a(K))
    env.out.print(P.b(K))
