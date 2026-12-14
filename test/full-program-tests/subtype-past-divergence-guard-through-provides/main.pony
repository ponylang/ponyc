// Q.f's result wraps Q's type argument in another W at each level, so the
// direct check of Q[P1] <: I never repeats a query. Q lists A after `is`, and
// A <: I, so Q[P1] <: I. The program checks Q[P1] <: I in an assignment, a
// constraint, iftype, a method-guard specialization, a match and `is`, and
// each check must succeed.
primitive P1
class W[X]

interface I
  fun f(): I
  fun o(): U32

trait A
  fun f(): A
  fun o(): U32

class Q[X] is A
  let _n: U32
  new create(n: U32) => _n = n
  fun f(): Q[W[X]] => Q[W[X]](_n + 1)
  fun o(): U32 => _n

primitive M
  fun constrained[T: I](t: T): U32 =>
    t.o()

  fun narrowed[T](t: T): String =>
    iftype T <: I then "y" else "n" end

  fun specialized[T: Any ref](): String iftype T <: I =>
    "y"

  fun specialized[T: Any ref](): String =>
    "n"

  fun matched[T](t: T): String =>
    match t
    | let i: I => "y"
    else
      "n"
    end

actor Main
  new create(env: Env) =>
    let q = Q[P1](7)
    let i: I = q
    let result: String val =
      i.o().string() + M.constrained[Q[P1]](q).string() +
        M.narrowed[Q[P1]](q) + M.specialized[Q[P1]]() + M.matched[Q[P1]](q) +
        (if q is i then "y" else "n" end)

    if result == "77yyyy" then
      env.exitcode(1)
    else
      env.err.print(result)
    end
