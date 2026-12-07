// A lambda that captures `vv = v`, and a partial application of v.size,
// built from a Vec[A] in the branch, have Vec[A] fields, which meet Vec's
// constraint for any A. Expects "11" and "no".
use "collections/persistent"

trait val Bar
  fun bar(): String

class val Baz is Bar
  new val create() => None
  fun bar(): String => "baz"

class val C1
  new val create() => None

primitive P
  fun f[A: Any val](a: A): String =>
    iftype A <: Bar val then
      let v = Vec[A].push(a)
      let k = {()(vv = v): USize => vv.size()} val
      let n = v~size()
      k().string() + n().string()
    else
      "no"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz))
    env.out.print(P.f[C1](C1))
