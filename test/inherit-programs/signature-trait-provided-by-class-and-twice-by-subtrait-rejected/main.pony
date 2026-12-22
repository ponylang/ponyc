// S provides T as both T[U8, U16] and T[U16, U16], and C provides S and
// T[U8, U32]. So C gets T's m() under three sets of type arguments, and doesn't
// define it. Expects one error, for C, with the two sets that S provides.
trait T[A: Any val, B: Any val]
  fun m(): String => iftype B <: U32 val then "u32" else "other" end

trait S is (T[U8, U16] & T[U16, U16])

class C is (T[U8, U32] & S)
  new create() => None

actor Main
  new create(env: Env) => env.out.print(C.m())
