// An actor made as Static[(U8 | None)] is a Static[(None | U8)] too. It has to
// handle a message that the program sends to it only as a Static[(None | U8)],
// whether the type checker or a match made it one. The type of a message's
// argument can be the type argument too. Each actor makes the next one, so the
// output is always in the same order.

actor Static[A]
  let _env: Env
  new create(env: Env) => _env = env
  be apply(x: String) =>
    _env.out.print("static " + x)
    Match(Matched[(U8 | None)](_env))

actor Matched[A]
  let _env: Env
  new create(env: Env) => _env = env
  be apply(x: String) =>
    _env.out.print("matched " + x)
    let made: Sent[(None | U8)] = Sent[(U8 | None)](_env)
    made(7)

actor Sent[A: Any val]
  let _env: Env
  new create(env: Env) => _env = env
  be apply(x: A) =>
    match x
    | let n: U8 => _env.out.print("sent " + n.string())
    else
      _env.out.print("sent something else")
    end

primitive Match
  fun apply(a: Any tag) =>
    match a
    | let m: Matched[(None | U8)] tag => m("text")
    end

actor Main
  new create(env: Env) =>
    let made: Static[(None | U8)] = Static[(U8 | None)](env)
    made("text")
