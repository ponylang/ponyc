// `run` on the intersection can take a U8, because AcceptsAny's `run` does. An
// OnlyMakes isn't an AcceptsAny, and its own `run` can't take a U8. So an
// OnlyMakes never gets that message, and has no code for it. OnlyMakes has two
// equivalent types here, and that has to be true for both.

interface val Make
  new val create()

trait tag AcceptsMake
  be run[A: Make val](out: OutStream)

trait tag AcceptsAny
  be run[A: Any val](out: OutStream)

actor OnlyMakes[T] is AcceptsMake
  be run[A: Make val](out: OutStream) =>
    A.create()
    out.print("made")

actor Both is (AcceptsMake & AcceptsAny)
  be run[A: Any val](out: OutStream) => None

class val Made
  new val create() => None

primitive First
  fun apply(out: OutStream) =>
    let only: AcceptsMake = OnlyMakes[(U8 | None)]
    let both: (AcceptsMake & AcceptsAny) = Both
    both.run[U8](out)
    Second(out)

primitive Second
  fun apply(out: OutStream) =>
    Third(out, OnlyMakes[(None | U8)])

primitive Third
  fun apply(out: OutStream, only: OnlyMakes[(U8 | None)]) =>
    only.run[Made](out)

actor Main
  new create(env: Env) => First(env.out)
