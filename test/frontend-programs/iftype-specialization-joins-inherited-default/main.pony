use @pony_exitcode[None](code: I32)

trait T
  fun f(): U8 => 4

class C[A: Any val] is T
  // The trait provides the default, so this specialization joins it.
  fun f(): U8 iftype A <: U8 => 1

trait G
  fun g[B: Any val](b: B): U8 => 4

class D is G
  // The same with a guard on the method's own type parameter.
  fun g[B: Any val](b: B): U8 iftype B <: U8 => 1

trait P[A: Any val]
  fun h(): U8 => 4

trait Q[A: Any val] is P[A]
  // A trait's specialization joins its parent trait's default.
  fun h(): U8 iftype A <: U8 => 1

class E[A: Any val] is Q[A]

actor Main
  new create(env: Env) =>
    var r: I32 = 0
    if C[U8].f() == 1 then r = r + 1 end
    if C[U32].f() == 4 then r = r + 2 end
    if D.g[U8](0) == 1 then r = r + 4 end
    if D.g[U32](0) == 4 then r = r + 8 end
    if E[U8].h() == 1 then r = r + 16 end
    if E[U32].h() == 4 then r = r + 32 end
    @pony_exitcode(r)
