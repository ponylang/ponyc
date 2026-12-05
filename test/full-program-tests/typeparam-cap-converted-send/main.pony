// A value of a type parameter's type, converted with `consume val`, is sent
// to another actor, and the receiver reads it after both actors collect
// garbage.
use @pony_ctx[Pointer[None]]()
use @pony_triggergc[None](ctx: Pointer[None])

class A
  var n: U64
  new iso create(n': U64) => n = n'

actor Receiver
  let _out: OutStream

  new create(out: OutStream) => _out = out

  be take(v: (A val | String val)) =>
    @pony_triggergc(@pony_ctx())
    match v
    | let a: A val => _out.print("val " + a.n.string())
    | let s: String val => _out.print("string " + s)
    end

primitive Sender
  fun send[T: A iso](r: Receiver, x: T) =>
    r.take(consume val x)

actor Main
  new create(env: Env) =>
    let r = Receiver(env.out)
    Sender.send[A iso](r, A(9))
    @pony_triggergc(@pony_ctx())
