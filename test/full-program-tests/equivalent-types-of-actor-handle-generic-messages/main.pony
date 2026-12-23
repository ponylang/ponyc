// An actor made as an Early[(U8 | None)] is an Early[(None | U8)] too, and has
// to handle each generic message that the program sends to it only as the
// second. Early has its messages when reach links its two types, and Late gets
// them afterwards.

actor Early[A]
  let _env: Env
  new create(env: Env) => _env = env

  be run[B: Stringable val](x: B) =>
    _env.out.print("early " + x.string())

  be finish() => StartLate(_env)

actor Late[A]
  let _env: Env
  new create(env: Env) => _env = env

  be run[B: Stringable val](x: B) =>
    _env.out.print("late " + x.string())

primitive StartLate
  fun apply(env: Env) => UseLate(Late[(U8 | None)](env))

primitive UseLate
  fun apply(late: Late[(None | U8)]) =>
    late.run[U32](8)
    late.run[String]("text")

actor Main
  new create(env: Env) =>
    let early: Early[(None | U8)] = Early[(U8 | None)](env)
    early.run[U32](7)
    early.run[String]("text")
    early.finish()
