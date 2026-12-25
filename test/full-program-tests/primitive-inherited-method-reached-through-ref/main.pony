// A call on an I ref makes the method for each type that is an I. In a
// primitive, `this` is a P ref there, and the calls on it have to compile. The
// call goes through an interface without bodies, and the program has no other P
// ref. For a T ref, the compiler also makes the methods that T's bodies call.
use @pony_exitcode[None](code: I32)

interface I
  fun calls_fun(): I32
  fun ref calls_fun_ref(): I32
  fun ref calls_fun_box(): I32
  fun calls_fun_tag(): I32
  fun ref calls_init(): I32

trait T
  fun calls_fun(): I32 => this.on_fun[U8]()
  fun on_fun[A](): I32 => 1

  fun ref calls_fun_ref(): I32 => this.on_fun_ref()
  fun ref on_fun_ref(): I32 => 2

  fun ref calls_fun_box(): I32 => this.on_fun_box()
  fun on_fun_box(): I32 => 4

  fun calls_fun_tag(): I32 => this.on_fun_tag()
  fun tag on_fun_tag(): I32 => 8

  // The runtime also calls the _init of a primitive, with a val receiver.
  fun ref calls_init(): I32 => this._init(); 16
  fun ref _init() => None

primitive P is T
  fun _init() => None

class C is T

actor Main
  new create(env: Env) =>
    let i: I ref = C
    @pony_exitcode(
      i.calls_fun()
        + i.calls_fun_ref()
        + i.calls_fun_box()
        + i.calls_fun_tag()
        + i.calls_init()
        + P.calls_fun()
        + (P.calls_fun_tag() * 4))
