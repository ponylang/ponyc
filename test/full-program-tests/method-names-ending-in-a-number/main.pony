// The number at the end of `send_2` and `f_2` must match the element count of
// the tuple in `send` and `f`. With `_` after the count in a tuple's mangle,
// each pair would have one mangled name.
trait val T
  fun send(p: (String, U8)): String
  fun send_2(s: String, n: U8): String
  fun f(): (String, U8)
  fun f_2(s: String): U8

class val C is T
  fun send(p: (String, U8)): String => "send " + p._1 + " " + p._2.string()
  fun send_2(s: String, n: U8): String => "send_2 " + s + " " + n.string()
  fun f(): (String, U8) => ("f", 1)
  fun f_2(s: String): U8 => 2

class val D is T
  fun send(p: (String, U8)): String => "D"
  fun send_2(s: String, n: U8): String => "D"
  fun f(): (String, U8) => ("D", 0)
  fun f_2(s: String): U8 => 0

actor Main
  new create(env: Env) =>
    show(env, C)
    show(env, D)

  fun show(env: Env, t: T) =>
    env.out.print(t.send(("a", 1)))
    env.out.print(t.send_2("b", 2))
    env.out.print(t.f()._1)
    env.out.print(t.f_2("x").string())
