// Each method of G and T puts other type arguments in place of its own. The
// chain of pairs that drop and swap lead to ends, but only after more than four
// pairs. Reach finds G[String, None, String] first, and starts its check there,
// which isn't where the type checker started.
interface T[A, B, C]
  fun drop(): T[A, None, B]
  fun swap(): T[B, A, B]
  fun name(): String

class G[A, B, C]
  new create() => None
  fun drop(): G[A, None, B] => G[A, None, B]
  fun swap(): G[B, A, B] => G[B, A, B]
  fun name(): String => "G"

actor Main
  new create(env: Env) =>
    let t: T[None, String, None] = G[None, String, None]
    let u = t.swap()
    let any: Any ref = G[None, String, None].swap()
    let matched =
      match any
      | let v: T[String, None, String] => v.drop().swap().name()
      else ""
      end

    if (t.name() == "G") and (u.name() == "G") and (u.drop().name() == "G") and
      (matched == "G")
    then
      env.exitcode(1)
    else
      env.err.print("matched=" + matched)
    end
