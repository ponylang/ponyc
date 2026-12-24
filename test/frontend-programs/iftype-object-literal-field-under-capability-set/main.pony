// The literal captures `a`. The condition's capability is the set #read, so the
// class has a Named box field. Expects "D" and "else".
interface Named
  fun name(): String

class D is Named
  new create() => None
  fun name(): String => "D"

primitive P
  fun f[A: Any #read](a: A): String =>
    iftype A <: Named #read then
      let s: Stringable box = object is Stringable
        fun string(): String iso^ => a.name().clone()
      end
      s.string()
    else
      "else"
    end

actor Main
  new create(env: Env) =>
    env.out.print(P.f[D ref](D))
    env.out.print(P.f[String val]("s"))
