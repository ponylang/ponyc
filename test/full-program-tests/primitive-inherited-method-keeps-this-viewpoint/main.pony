// In a fun box that a primitive inherits, `this` has the capability of the
// receiver, as it does in a class. In a method that's written in the primitive,
// a call on `this` always has a val receiver. Each check adds a bit to the exit
// code.
use @pony_exitcode[None](code: I32)

class Holder

primitive Expect
  fun val_if[A: Any #read](bit: I32, is_val: Bool): I32 =>
    iftype A <: Holder val then
      if is_val then bit else 0 end
    else
      if is_val then 0 else bit end
    end

trait T
  fun inherited(bit: I32, is_val: Bool): I32 =>
    this.which(bit, is_val)

  fun without_this(bit: I32, is_val: Bool): I32 =>
    which(bit, is_val)

  fun in_literal(bit: I32, is_val: Bool): I32 =>
    let me = this
    object box
      fun apply(): I32 => me.which(bit, is_val)
    end()

  fun which(bit: I32, is_val: Bool): I32

primitive P is T
  fun which(bit: I32, is_val: Bool): I32 =>
    Expect.val_if[this->Holder ref](bit, is_val)

  fun own(bit: I32, is_val: Bool): I32 =>
    this.which(bit, is_val)

class C is T
  fun which(bit: I32, is_val: Bool): I32 =>
    Expect.val_if[this->Holder ref](bit, is_val)

actor Main
  new create(env: Env) =>
    let p_box: P box = P
    let t_box: T box = P
    let union: (P val | C box) = P
    @pony_exitcode(
      P.inherited(1, true)
        + p_box.inherited(2, false)
        + t_box.inherited(4, false)
        + union.inherited(8, false)
        + p_box.without_this(16, false)
        + t_box.in_literal(32, false)
        + p_box.own(64, true)
        + C.inherited(128, false))
