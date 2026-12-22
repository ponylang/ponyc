// The program sends `run` to an actor through an interface, then as a
// Worker[Second], and the actor is a Worker[First]. A Worker[Second] and the
// interface have one name for the message, but they trace a Held in it
// differently. It's a Thing tag for the first, and a Held val for the second.
// Reach finds the interface before Worker[Second]. The sender and the receiver
// of a message have to trace it the same way, or the garbage collector's counts
// for the objects under the Held are wrong, and the program crashes.

class Leaf

trait Thing

class Held is Thing
  let leaf: Leaf = Leaf
  let data: Array[U64] = Array[U64].init(3, 64)

class Other is Thing

class Unrelated

interface tag Runs
  be run(x: (Other tag | Held val))

type First is (Unrelated val | Thing tag)
type Second is (Thing tag | Unrelated val)

actor Worker[X: Any #send]
  let _main: Main
  var _kept: Array[X] = Array[X]
  var _count: USize = 0

  new create(main: Main) => _main = main

  be run(x: X) =>
    _count = _count + 1
    if _kept.size() > 100 then try _kept.shift()? end end
    _kept.push(consume x)

  be finish() =>
    _kept.clear()
    _main.finished(_count)

actor Main
  let _env: Env
  let _worker: Worker[First]
  var _rounds: USize = 0

  new create(env: Env) =>
    _env = env
    _worker = Worker[First](this)
    let runs: Runs = _worker
    runs.run(recover val Held end)
    next()

  be next() =>
    SendAsSecond(_worker)

  be finished(count: USize) =>
    _rounds = _rounds + 1
    if _rounds < 400 then
      next()
    else
      _env.out.print(count.string() + " messages handled")
    end

primitive SendAsSecond
  fun apply(worker: Worker[First]) =>
    let second: Worker[Second] = worker
    var i: USize = 0
    while i < 100 do
      second.run(recover val Held end)
      i = i + 1
    end
    second.finish()
