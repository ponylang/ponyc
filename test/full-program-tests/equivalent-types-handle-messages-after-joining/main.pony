// The type checker can't compare Two with Three, because it stops after a
// number of nested levels. It can compare One with each of them, so all three
// are one type. The program sends `run` to an actor as each of the three, and
// each writes the parameter type differently, so there are three messages.
// Reach finds One last, when Two and Three each have only their own message,
// and the actor made as a Worker[Three] has to handle the one for Worker[Two].

class val A
class val Box[X]

type One is (A | None | Box[One])
type Two is (None | A | Box[(A | None | Box[Two])])
type Three is (Box[(A | None | Box[(A | None | Box[Three])])] | A | None)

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
    let two = Worker[Two](this)
    let three = Worker[Three](this)
    Worker[Three].second(this, 1)
    Worker[Three].third(this, 1)
    two.run(None)
    three.run(None)
    later(three)

  be later(three: Worker[Three]) =>
    Connect(three)

  be ran() =>
    _ran = _ran + 1
    if _ran == 3 then _env.out.print("three messages handled") end

primitive Connect
  fun apply(three: Worker[Three]) =>
    let one: Worker[One] = three
    let two: Worker[Two] = one
    two.run(None)
