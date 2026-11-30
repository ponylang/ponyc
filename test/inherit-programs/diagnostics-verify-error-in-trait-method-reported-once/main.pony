// C1 and C2 both get f() from T, whose try can never error. That error is
// found when T is verified and reported once, not again for C1 or C2.
// Expects one error.
trait T
  fun f(): U8 => try 1 else 2 end

class C1 is T
class C2 is T

actor Main
  new create(env: Env) => None
