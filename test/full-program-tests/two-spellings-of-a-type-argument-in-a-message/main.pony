// `Sink[String iso^]` and `Sink[String iso]` are different types, and only the
// second one is a `Target[String iso]`. The behavior of the trait has another
// tuple parameter than the behavior of the actor, so it has another name. The
// actor's dispatch function must have both, or the message through the trait is
// lost.
trait tag Target[A: #any*]
  be put(p: (String, U8))

actor Sink[A: #any*] is Target[A]
  let _env: Env

  new create(env: Env) =>
    _env = env

  be put(p: ((String | None), U8)) =>
    match p._1
    | let s: String => _env.out.print(s)
    end

class Holder[A: Any #send]
  let sink: Sink[A^]

  new create(env: Env) =>
    sink = Sink[A^](env)

actor Main
  new create(env: Env) =>
    Holder[String iso](env).sink.put((None, 1))
    later(env)

  fun later(env: Env) =>
    let s = Sink[String iso](env)
    s.put(("direct", 1))
    let t: Target[String iso] = s
    t.put(("trait", 2))
