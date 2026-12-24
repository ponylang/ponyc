// An iftype and the guard of a specialization compare exact capabilities, so
// they can tell a union of one machine word and the word apart. That has to
// give the same result at run time as in the type checker.

type OrBox[A] is (A | U8 box)

primitive IsBox
  fun apply[A: Any #read](): Bool =>
    iftype A <: U8 box then true else false end

class Pick[A: Any #read, B: Any #read]
  fun name(): (U64 | String) => U64(7)
  fun name(): String iftype A <: B => "narrow"

actor Main
  new create(env: Env) =>
    // The type checker chooses the specialization, which returns a String.
    let name: String = Pick[U8, OrBox[U8]].name()

    if not IsBox[OrBox[U8]]() and IsBox[U8 box]() and (name == "narrow") then
      env.exitcode(1)
    end
