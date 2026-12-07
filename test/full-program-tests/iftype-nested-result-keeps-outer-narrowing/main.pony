// Inside the outer branch, a is the outer narrowing, a Bar. The inner
// iftype's array type has the outer narrowing as its type argument, so its
// elements are Bars outside the inner iftype. Expects "baz", "c2c2" and
// "no".
trait val Bar
  fun bar(): String

trait val Qux

class val Baz is (Bar & Qux)
  new val create() => None
  fun bar(): String => "baz"

class val C2 is Bar
  new val create() => None
  fun bar(): String => "c2"

primitive P
  fun f[A: Any val](a: A): String =>
    iftype A <: Bar then
      let arr =
        iftype A <: Qux then
          recover val [a] end
        else
          recover val [a; a] end
        end
      var s = ""
      for x in arr.values() do s = s + x.bar() end
      s
    else
      "no"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[Baz](Baz))
    env.out.print(P.f[C2](C2))
    env.out.print(P.f[String]("s"))
