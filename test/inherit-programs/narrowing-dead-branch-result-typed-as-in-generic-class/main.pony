// Foo[A].f joins a match on x, inside an iftype A <: String branch, with "e".
// In that branch x is a String, so the match covers it and r is a String. Bar
// is Foo[(String | U8)], where the branch can't run, and r is still a String,
// as in a generic class. Expects exact.
primitive Show
  fun apply[T: Any val](t: T): String =>
    iftype T <: String then "exact" else "wide" end
trait Foo[A: Any val]
  fun f(x: A): String =>
    let r = iftype A <: String then match x | let s: String => s end else "e" end
    Show(r)
class Bar is Foo[(String | U8)]
  new create() => None
actor Main
  new create(env: Env) => env.out.print(Bar.f(U8(1)))
