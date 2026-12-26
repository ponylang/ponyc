// Two types can differ only in the type arguments of an alias, and still be two
// types.
// An alias can be in its own type argument, or get back to itself with other
// type arguments. In Aliased and Turn, a ^ in the type argument changes which
// type the alias is: Aliased[String iso^] is Array[String iso], and
// Aliased[String iso] is Array[String iso!].

type Id[X] is X
type Aliased[X: #any*] is Array[X!]
type Turn[X: #any*, Y: #any*] is (None | X! | Array[Turn[Y, X]])
type Swap[X, Y] is (X | Array[Swap[Y, X]])
type Nest[X] is (None | X | Array[Nest[X]] val)

primitive Q
  fun id[A: Any ref](): String =>
    iftype A <: Array[Array[U32] ref] ref then "U32" else "other" end

  fun swap[A](): String =>
    iftype A <: Array[Swap[String, U32]] ref then "U32" else "other" end

  fun aliased(x: Any ref): String =>
    match x
    | let _: Array[Aliased[String iso]] => "iso!"
    | let _: Array[Aliased[String iso^]] => "iso"
    else "other" end

  fun turn(x: Any ref): String =>
    match x
    | let _: Array[Turn[U8, String iso]] => "iso!"
    | let _: Array[Turn[U8, String iso^]] => "iso"
    else "other" end

actor Main
  new create(env: Env) =>
    env.out.print(Q.id[Array[Id[Array[Id[String]]]]]())
    env.out.print(Q.id[Array[Id[Array[Id[U32]]]]]())
    env.out.print(Q.swap[Array[Swap[String, Bool]]]())
    env.out.print(Q.swap[Array[Swap[String, U32]]]())
    env.out.print(Q.aliased(Array[Aliased[String iso^]]))
    env.out.print(Q.aliased(Array[Aliased[String iso]]))
    env.out.print(Q.turn(Array[Turn[U8, String iso^]]))
    env.out.print(Q.turn(Array[Turn[U8, String iso]]))

    let nest: Nest[Nest[String]] =
      recover val [as Nest[String]: "inner"] end
    match nest
    | None => env.out.print("None")
    | let a: Array[Nest[Nest[String]]] val =>
      env.out.print("array of " + a.size().string())
    | let s: String => env.out.print("String")
    end
