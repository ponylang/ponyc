// In T's methods, v() has T's type (U64 | None). C's v returns a U64, N's
// None and D's the union. The matches use a capture, a None case, a guard,
// a capture of the union type, a parenthesised scrutinee and an else, and
// t.u() calls through a T. Expects "1 union 1 1 0 none e 9 big union 1".
trait T
  fun v(): (U64 | None)
  fun w(): U64 => match v() | let x: U64 => x else 0 end
  fun u(): String =>
    match v()
    | None => "none"
    | let x: U64 if x > 5 => "big"
    | let y: (U64 | None) => "union " + (try y as U64 else 0 end).string()
    end
  fun s(): String => match (v()) | let x: U64 => x.string() else "e" end

class C is T
  var n: U64 = 1
  fun v(): U64 => n

class N is T
  fun v(): None => None

class D is T
  fun v(): (U64 | None) => 9

actor Main
  new create(env: Env) =>
    let c = C
    let t: T = C
    env.out.print(c.w().string() + " " + c.u() + " " + c.s() + " " +
      N.w().string() + " " + N.u() + " " + N.s() + " " +
      D.w().string() + " " + D.u() + " " + t.u())
