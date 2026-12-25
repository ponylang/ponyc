// The runtime calls the _init and the _final of a primitive with a val
// receiver, and the _final of a class or an actor with a box one. Each of these
// methods adds a bit to the exit code if its `this->` is right.
use @pony_exitcode[None](code: I32)
use @pony_get_exitcode[I32]()

class Holder

primitive Expect
  fun is_val[A: Any #any](bit: I32) =>
    iftype A <: Any val then _add(bit) end

  fun is_box[A: Any #any](bit: I32) =>
    iftype A <: Any val then
      None
    elseif A <: Any ref then
      None
    elseif A <: Any box then
      _add(bit)
    end

  fun _add(bit: I32) =>
    @pony_exitcode(@pony_get_exitcode() + bit)

primitive Declared
  fun _init() => Expect.is_val[this->Holder ref](1)
  fun _final() => Expect.is_val[this->Holder ref](2)

trait Provider
  fun _init() => Expect.is_val[this->Holder ref](4)
  fun _final() => Expect.is_val[this->Holder ref](8)

primitive Inherited is Provider

class Finalised
  fun _final() => Expect.is_box[this->Holder ref](16)

actor Main
  let finalised: Finalised = Finalised

  new create(env: Env) =>
    let anonymous = object
      fun _init() => Expect.is_val[this->Holder ref](64)
      fun _final() => Expect.is_val[this->Holder ref](128)
    end

  fun _final() => Expect.is_box[this->Holder ref](32)
