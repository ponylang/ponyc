// Each use of the alias ReadC is before its declaration. ReadC is `C box` in
// all of them, and `C ref` doesn't fit that in a constraint or an `iftype`. The
// method that runs has to be the one whose result type the call has.
class C

trait Kind[A: Any #read, T: Any #read]
  fun kind(): (U64 | String) => 7
  fun kind(): String iftype A <: T or A <: String box => "special"

class ByArgument[A: Any #read] is Kind[A, ReadC]
  new create() => None

interface val Chooses[A: Any #read]
  fun choose(): (U64 | String)
  fun choose(): String iftype A <: C box

primitive Chooser[A: Any #read]
  fun choose(): (U64 | String) => 8
  fun choose(): String iftype A <: ReadC => "special"

primitive Condition[A: Any #read]
  fun apply(): String =>
    iftype A <: ReadC then "yes" else "no" end

// ReadC has to fit the constraint of Only.
type Reads is Only[ReadC]
type Only[X: C box] is Array[X]

actor Main
  new create(env: Env) =>
    env.out.print(ByArgument[C ref].kind().string())
    env.out.print(ByArgument[C box].kind().string())

    let ref_chooser: Chooses[C ref] = Chooser[C ref]
    let box_chooser: Chooses[C box] = Chooser[C box]
    env.out.print(ref_chooser.choose().string())
    env.out.print(box_chooser.choose().string())

    env.out.print(Condition[C ref]() + " " + Condition[C box]())

    let reads: Reads = [C]
    env.out.print(reads.size().string())

type ReadC is (C ref | C box)
