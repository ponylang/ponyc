interface Maker
  new ref make() ?

interface MakerN
  new ref make()

interface Extra
  new ref extra() ?

interface Runner
  new ref create()

interface PartialRunner
  new ref create()
  fun run() ?

class Total
  new ref make() => None
  new ref create() => None
  new ref extra() ? => error
  fun run() ? => error

class Partial
  new ref make() ? => error

class Guard
  let _log: Array[String]

  new create(log: Array[String]) =>
    _log = log

  fun ref dispose() =>
    _log.push("disposed")

// Each default argument has an iftype on the method's own type parameter.
primitive Defaults
  fun made[A: Maker ref](
    x: String =
      iftype A <: MakerN ref then
        A.make()
        "made"
      else
        "not made"
      end)
    : String
  =>
    x

  fun constructor[A: Maker ref](
    x: String =
      iftype A <: Extra ref then
        let log = Array[String]
        try
          with g = Guard(log) do A.extra()? end
        end
        try
          try error else A.extra()? then log.push("then") end
        end
        ",".join(log.values())
      else
        "no extra"
      end)
    : String
  =>
    x

  fun method[A: Runner ref](
    x: String =
      iftype A <: PartialRunner ref then
        let log = Array[String]
        try
          with g = Guard(log) do A.create().run()? end
        end
        try
          try error else A.create().run()? then log.push("then") end
        end
        ",".join(log.values())
      else
        "no run"
      end)
    : String
  =>
    x

// Each call copies a default argument, with Z in place of A.
primitive Callers
  fun made[Z: Maker ref](): String =>
    Defaults.made[Z]()

  fun constructor[Z: Maker ref](): String =>
    Defaults.constructor[Z]()

  fun method[Z: Runner ref](): String =>
    Defaults.method[Z]()

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    check("made", Callers.made[Total](), "made")
    check("not made", Callers.made[Partial](), "not made")
    check("constructor", Callers.constructor[Total](), "disposed,then")
    check("method", Callers.method[Total](), "disposed,then")

  fun check(name: String, actual: String, expected: String) =>
    if actual != expected then
      _env.err.print("failed: " + name + ": " + actual)
      _env.exitcode(1)
    end
