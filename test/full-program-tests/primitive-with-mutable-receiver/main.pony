// Without the FFI, no primitive is a ref, a trn or an iso when the program
// runs. But a call on one has to compile. Each receiver has a method of its own,
// because one call is enough to make the method for the others.
use @pony_exitcode[None](code: I32)

trait T

primitive P is T
  fun on_ref(): I32 => 4
  fun on_iso(): I32 => 4
  fun on_trn(): I32 => 4
  fun partial_application(): I32 => 4
  fun generic[A](): I32 => 4
  fun tag other_tag(): I32 => 4

class C is T

actor Main
  new create(env: Env) =>
    let t: T ref = C
    let from_match =
      match t
      | let p: P ref =>
        let f = p~partial_application()
        p.on_ref() + f() + p.generic[U8]() + p.other_tag()
      else
        I32(16)
      end
    let from_try =
      try make_iso()?.on_iso() + make_trn()?.on_trn() else I32(32) end
    // The same fun tag with a val receiver.
    let from_val = P.other_tag()
    @pony_exitcode(from_match + from_try + from_val)

  fun tag make_iso(): P iso^ ? => error
  fun tag make_trn(): P trn^ ? => error
