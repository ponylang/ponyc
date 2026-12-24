// The pattern is the narrowed type parameter itself, in an inherited method.
interface Sized
  fun size(): USize

interface Holder[X] is Sized
  fun size(): USize => 1

class Only[X] is Holder[X]

trait Tr[A: Any val]
  fun f(x: (A | None)): String =>
    iftype A <: Sized #any then
      match \exhaustive\ x
      | let a: A => "a"
      | None => "none"
      end
    else
      "not sized"
    end

class Impl[Y] is Tr[Holder[Y] val]

actor Main
  new create(env: Env) =>
    env.out.print(Impl[U8].f(recover val Only[U8] end))
    env.out.print(Impl[U8].f(None))
