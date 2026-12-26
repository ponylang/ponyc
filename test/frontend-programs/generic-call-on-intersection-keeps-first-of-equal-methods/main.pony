// With Z filled in, First's and Second's methods take the same types. Only
// First's needs a concrete type argument, but that doesn't make Second's the
// better match: type_name gets the default type argument of the first member.
// The default argument that runs is that of Both, whichever member has one.
// Expects 3, 3 and "P1".
interface val Make
  new val create()
  fun name(): String

class val P1 is Make
  new val create() => None
  fun name(): String => "P1"

interface First
  fun ref m[T: Make val](a: U32 = 1): U32
  fun ref only_first[T: Make val](a: U32 = 1): U32
  fun ref type_name[T: Make val = P1](): String

interface Second[Z: Any val]
  fun ref m[T: Z](b: U32 = 2): U32
  fun ref only_first[T: Z](a: U32): U32
  fun ref type_name[T: Z](): String

class Both
  fun ref m[T: Any val](a: U32 = 3): U32 => a
  fun ref only_first[T: Any val](a: U32 = 3): U32 => a
  fun ref type_name[T: Any val](): String =>
    iftype T <: P1 then "P1" else "other" end

actor Main
  new create(env: Env) =>
    let both: (First & Second[Make val]) = Both
    env.out.print(both.m[P1]().string())
    env.out.print(both.only_first[P1]().string())
    env.out.print(both.type_name())
