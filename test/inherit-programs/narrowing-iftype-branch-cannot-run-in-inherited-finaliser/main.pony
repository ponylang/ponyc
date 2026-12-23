// C inherits a _final() whose iftype branch makes a Show[A], and C fills A with
// P, which is not Stringable, so the branch can't run. Expects the program to
// compile and print "ok": the finaliser's dead branch is no error.
primitive P
class Show[X: Stringable val]
  new create() => None
  fun size(): USize => 0
trait Foo[A: Any val]
  fun _final() =>
    iftype A <: Stringable val then
      Show[A].size()
    end
class C is Foo[P]
  new create() => None
actor Main
  new create(env: Env) =>
    C
    env.out.print("ok")
