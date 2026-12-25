// An `iftype` condition or a method guard compares capabilities exactly, so
// `(C ref | C box)` holds for `C ref` and for `C box`, and not for `C val`.
class C

primitive Condition[A: Any #read]
  fun apply(): String =>
    iftype A <: (C ref | C box) then "yes" else "no" end

primitive Guard[A: Any #read]
  fun apply(): String => "no"
  fun apply(): String iftype A <: (C ref | C box) => "yes"

primitive Pair[A: Any #read, B: Any #read]
  fun apply(): String =>
    iftype (A, B) <: ((C ref | C box), C val) then "yes" else "no" end

trait val Inherited[A: Any #read]
  fun choose(): String => "no"
  fun choose(): String iftype A <: (C ref | C box) => "yes"

primitive Inherits[A: Any #read] is Inherited[A]

// A type argument and a default type argument keep both members of the union, and
// `C val` doesn't fit `C box`.
primitive Argument[A: Any #read = (C val | C box)]
  fun apply(): String =>
    iftype A <: C box then "box" else "other" end

primitive Infer
  fun apply[A: (C ref | C box)](x: A): String =>
    iftype A <: C ref then "ref" else "box" end

primitive Branches[A: Any #read]
  fun apply(): String =>
    iftype A <: (C ref | C box) then "first" elseif A <: C ref then "second"
    else "none" end

primitive Constraint[A: (C ref | C box)]
  fun apply(): String => "ok"

// `(Any val | Any box)` holds for `C val` and `C box`, and not for `C ref`.
interface val Choose[A: Any #read]
  fun choose(): (U8 | String) iftype A <: (Any val | Any box)
  fun choose(): (U8 | String)

primitive Chooser[A: Any #read]
  fun choose(): (U8 | String) iftype A <: (Any val | Any box) => "special"
  fun choose(): (U8 | String) => 0

actor Main
  new create(env: Env) =>
    env.out.print("ref " + Condition[C ref]() + " " + Guard[C ref]() + " " +
      Pair[C ref, C val]() + " " + Inherits[C ref].choose())
    env.out.print("box " + Condition[C box]() + " " + Guard[C box]() + " " +
      Pair[C box, C val]() + " " + Inherits[C box].choose())
    env.out.print("val " + Condition[C val]() + " " + Guard[C val]() + " " +
      Pair[C val, C val]() + " " + Inherits[C val].choose())
    env.out.print(Constraint[C ref]() + " " + Constraint[C box]())

    env.out.print(Argument[(C val | C box)]() + " " + Argument())

    let mutable_c: C ref = C
    let boxed_c: C box = mutable_c
    env.out.print(Infer(mutable_c) + " " + Infer(boxed_c))

    let boxed: Choose[C box] = Chooser[C box]
    let value: Choose[C val] = Chooser[C val]
    let mutable: Choose[C ref] = Chooser[C ref]
    env.out.print(boxed.choose().string() + " " + value.choose().string() +
      " " + mutable.choose().string())

    env.out.print(Branches[C ref]() + " " + Branches[C box]() + " " +
      Branches[C val]())
