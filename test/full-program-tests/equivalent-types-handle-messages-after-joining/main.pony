// One, Two and Three are one type. The program sends `run` to an actor as each
// of the three, and each writes the parameter type differently, so there are
// three messages. ponyc can't compare Two and Three, because it takes too many
// steps, so nothing connects them until reach finds One. The actor made as a
// Worker[Three] has to handle the messages of all three.

// The types below have guard() because TwoGuard has an iftype guard. Without
// it, ponyc can compare all of them, and this program no longer tests types
// that ponyc can't compare.
interface TwoGuard
  fun guarded[TG: Any val](): (U8 | None)
  fun guarded[TG: Any val](): U8 iftype TG <: U8

interface val Mid
  fun turn(): Mid
  fun swap(): Mid
  fun guard(): TwoGuard

interface val R5[V, W, X, Y, Z]
  fun turn(): R5[W, X, Y, Z, V]
  fun swap(): R5[W, V, X, Y, Z]
  fun guard(): TwoGuard

interface val R3[X, Y, Z]
  fun turn(): R3[Y, Z, X]
  fun swap(): R3[Y, X, Z]
  fun guard(): TwoGuard

type One is (Mid | None)
type Two is (None | R5[U8, U16, U32, U64, U128])
type Three is (R3[U8, U16, U32] | None)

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
