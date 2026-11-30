// Combined[B] provides Group[B, B], whose check() narrows A and then, inside
// that branch, C. With B as Both, both narrowings hold and the inner branch
// adds a.score() and c.rank(). With B as U8, neither holds. Expects "7" and
// then "10".
interface val Scored
  fun score(): U64

interface val Ranked
  fun rank(): U64

primitive Both
  fun score(): U64 => 3
  fun rank(): U64 => 4

trait Group[A: Any val, C: Any val]
  fun check(a: A, c: C): U64 =>
    iftype A <: Scored then
      a.score()
      iftype C <: Ranked then a.score() + c.rank() else a.score() end
    else
      10
    end

primitive Combined[B: Any val] is Group[B, B]

actor Main
  new create(env: Env) =>
    env.out.print(Combined[Both].check(Both, Both).string())
    env.out.print(Combined[U8].check(1, 2).string())
