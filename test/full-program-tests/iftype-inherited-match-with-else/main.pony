// The condition's capability, #any, is wider than the type argument's, val. The
// match in the inherited copy of f must still use val.
interface Sized
  fun size(): USize

interface Named
  fun name(): String

interface Holder[X] is Sized
  fun size(): USize => 1

class Both[X] is (Holder[X] & Named)
  fun name(): String => "both"

class Only[X] is Holder[X]

trait Tr[A: Any val]
  fun f(x: A): String =>
    iftype A <: Sized #any then
      match x
      | let n: Named val => n.name()
      else
        "sized"
      end
    else
      "not sized"
    end

class Impl[Y] is Tr[Holder[Y] val]

actor Main
  new create(env: Env) =>
    env.out.print(Impl[U8].f(recover val Both[U8] end))
    env.out.print(Impl[U8].f(recover val Only[U8] end))
