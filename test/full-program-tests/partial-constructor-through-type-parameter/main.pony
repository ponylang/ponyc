interface RefMaker
  new ref make(fail: Bool) ?
  fun can_make()

interface RefMakerN
  new ref make(fail: Bool)
  fun never_raises()

interface TagMaker
  new tag make(fail: Bool) ?

interface ValMaker
  new val make(fail: Bool) ?

class CanRaise
  new ref make(fail: Bool) ? =>
    if fail then error end
  fun can_make() => None

class NeverRaises
  new ref make(fail: Bool) => None
  fun can_make() => None
  fun never_raises() => None

actor AnActor
  new make(fail: Bool) => None

primitive APrimitive
  new make(fail: Bool) ? =>
    if fail then error end

class Guard
  let _disposed: Array[String]

  new create(disposed: Array[String]) =>
    _disposed = disposed

  fun ref dispose() =>
    _disposed.push("disposed")

trait Factory[B: RefMaker ref]
  fun make(fail: Bool): B ? =>
    B.make(fail)?

primitive CanRaiseFactory is Factory[CanRaise]
primitive NeverRaisesFactory is Factory[NeverRaises]

primitive Calls
  // Whether the constructor raised an error.
  fun of_ref[B: RefMaker ref](fail: Bool): Bool =>
    try
      B.make(fail)?
      false
    else
      true
    end

  fun of_tag[B: TagMaker tag](fail: Bool): Bool =>
    try
      B.make(fail)?
      false
    else
      true
    end

  fun of_val[B: ValMaker val](fail: Bool): Bool =>
    try
      B.make(fail)?
      false
    else
      true
    end

  fun applied[B: RefMaker ref](fail: Bool): Bool =>
    let make = B~make()
    try
      make(fail)?
      false
    else
      true
    end

  fun inherited[B: RefMaker ref](factory: Factory[B] val, fail: Bool): Bool =>
    try
      factory.make(fail)?
      false
    else
      true
    end

  // Whether A is a RefMakerN. B is narrowed where A is, so the call needs no
  // `?`.
  fun narrowed[A: RefMaker ref, B: A](): Bool =>
    iftype A <: RefMakerN ref then
      B.make(true)
      true
    else
      false
    end

  // The error leaves the else clause, and the then clause still runs.
  fun in_else[B: RefMaker ref](log: Array[String]) ? =>
    try
      error
    else
      B.make(true)?
    then
      log.push("then")
    end

  // The error leaves the block, and dispose still runs.
  fun in_with[B: RefMaker ref](log: Array[String]) ? =>
    with guard = Guard(log) do
      B.make(true)?
    end

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    check("class", Calls.of_ref[CanRaise](true))
    check("class that succeeds", not Calls.of_ref[CanRaise](false))
    check("class that never raises", not Calls.of_ref[NeverRaises](true))
    check("actor", not Calls.of_tag[AnActor](true))
    check("primitive", Calls.of_val[APrimitive](true))
    check("primitive that succeeds", not Calls.of_val[APrimitive](false))
    check("partial application", Calls.applied[CanRaise](true))
    check("partial application that succeeds",
      not Calls.applied[CanRaise](false))
    check("inherited", Calls.inherited[CanRaise](CanRaiseFactory, true))
    check("inherited that never raises",
      not Calls.inherited[NeverRaises](NeverRaisesFactory, true))

    check("narrowed", Calls.narrowed[NeverRaises, NeverRaises]())
    check("not narrowed", not Calls.narrowed[CanRaise, CanRaise]())

    let log = Array[String]
    let else_raised = try Calls.in_else[CanRaise](log)?; false else true end
    check("else", else_raised)
    let with_raised = try Calls.in_with[CanRaise](log)?; false else true end
    check("with", with_raised)
    check("then and dispose", ",".join(log.values()) == "then,disposed")

  fun check(name: String, passed: Bool) =>
    if not passed then
      _env.err.print("failed: " + name)
      _env.exitcode(1)
    end
