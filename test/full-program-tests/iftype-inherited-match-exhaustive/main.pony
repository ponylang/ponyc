// Impl inherits f, whose match is on a value that iftype narrows. The inherited
// copy has both A's type argument, Holder[Y] ref, and the iftype's condition.
// They have different capabilities, so the match must use the type argument
// alone.
interface Sized
  fun size(): USize

interface Named
  fun name(): String

interface Holder[X] is Sized
  fun size(): USize => 1

class Both[X] is (Holder[X] & Named)
  fun name(): String => "both"

class Only[X] is Holder[X]

trait Tr[A: Any #any]
  fun f(x: A): String =>
    iftype A <: Sized #read then
      match \exhaustive\ x
      | let n: Named box => n.name()
      | let s: Sized box => "sized"
      end
    else
      "not sized"
    end

class Impl[Y] is Tr[Holder[Y] ref]

actor Main
  new create(env: Env) =>
    env.out.print(Impl[U8].f(Both[U8]))
    env.out.print(Impl[U8].f(Only[U8]))
