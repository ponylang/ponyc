// Bar gives A as String, so the iftype branch that breaks out of the loop with
// a U32 can't run for Bar. f() is checked once, in Foo. Expects y.
trait Foo[A: Any val]
  fun f(): String =>
    var i: USize = 0
    let r = while i < 3 do
      i = i + 1
      iftype A <: U8 then break U32(7) else "x" end
      "y"
    else
      "z"
    end
    r.string()
class Bar is Foo[String]
actor Main
  new create(env: Env) => env.out.print(Bar.f())
