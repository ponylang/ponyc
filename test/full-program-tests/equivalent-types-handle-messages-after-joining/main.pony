// The compiler can't compare Three with Four, because it stops after a number
// of nested levels, and these take 12. It can compare One with each, so all
// three are one type. The program sends `run` to an actor as each of the three,
// and each writes the parameter type differently, so there are three messages.
// Reach finds One last, when Three and Four each have only their own message,
// and the actor made as a Worker[Four] has to handle the one for Worker[Three].

class val A
class val Box[X]

type One is (A | None | Box[One])
type Three is
  (None | A | Box[(A | None | Box[(A | None | Box[Three])])])
type Four is
  (Box[(A | None | Box[(A | None | Box[(A | None | Box[Four])])])] | A | None)

actor Worker[X: Any #send]
  let _main: Main
  new create(main: Main) => _main = main
  new second(main: Main, x: U8) => _main = main
  new third(main: Main, x: U16) => _main = main
  be run(x: X) => _main.ran()

actor Main
  let _env: Env
  var _ran: U32 = 0

  new create(env: Env) =>
    _env = env
    let three = Worker[Three](this)
    let four = Worker[Four](this)
    Worker[Four].second(this, 1)
    Worker[Four].third(this, 1)
    three.run(None)
    four.run(None)
    later(four)

  be later(four: Worker[Four]) =>
    Connect(four)

  be ran() =>
    _ran = _ran + 1
    if _ran == 3 then _env.out.print("three messages handled") end

primitive Connect
  fun apply(four: Worker[Four]) =>
    let one: Worker[One] = four
    let three: Worker[Three] = one
    three.run(None)
