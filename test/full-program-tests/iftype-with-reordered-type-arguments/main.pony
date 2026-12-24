// Rot is a RotI for all type arguments, because f returns the interface again.
// The type arguments change places six times before the check gets back to a
// pair that it has seen. If the check stopped before that, the program wouldn't
// compile.

interface RotI[A, B]
  fun f(): RotI[B, A]

class Rot[A, B, C]
  new create() => None
  fun f(): Rot[B, C, A] => Rot[B, C, A]

actor Main
  new create(env: Env) =>
    env.out.print(is_rot[Rot[U8, U16, U32]]())
    env.out.print(is_rot[U8]())

  fun is_rot[A](): String =>
    iftype A <: RotI[I8, I16] then "yes" else "no" end
