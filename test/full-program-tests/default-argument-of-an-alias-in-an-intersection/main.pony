// An alias in an intersection counts as one member, so the first member that
// takes no argument gives the default. The way to the value and the place of
// the aliases must not change that.
trait M1
  fun q(a: I32 = 1): I32

trait M2
  fun q(a: String): I32

trait M3
  fun q(a: (I32 | None) = 2): I32

class C is (M1 & M2 & M3)
  fun q(a: (I32 | None | String) = None): I32 =>
    match a
    | let n: I32 => n
    else
      9
    end

type Before is (M2 & M3)
type OuterBefore is (M1 & Before)

class F
  let _before: OuterBefore = C
  let _after: OuterAfter = C

  fun ref before(): I32 =>
    let g = _before~q()
    g()

  fun ref after(): I32 =>
    let g = _after~q()
    g()

  fun param_before(x: OuterBefore): I32 =>
    let g = x~q()
    g()

  fun param_after(x: OuterAfter): I32 =>
    let g = x~q()
    g()

  fun view_before(x: box->OuterBefore): I32 =>
    let g = x~q()
    g()

  fun view_after(x: box->OuterAfter): I32 =>
    let g = x~q()
    g()

type After is (M2 & M3)
type OuterAfter is (M1 & After)

actor Main
  new create(env: Env) =>
    env.out.print(F.before().string())
    env.out.print(F.after().string())
    env.out.print(F.param_before(C).string())
    env.out.print(F.param_after(C).string())
    env.out.print(F.view_before(C).string())
    env.out.print(F.view_after(C).string())
