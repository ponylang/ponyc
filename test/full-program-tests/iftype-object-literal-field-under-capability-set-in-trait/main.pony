// In a trait's default method, the literal's field `_a: A` names the
// narrowing of A, whose capability is the set #read, so the class has a
// Named box field. Expects "D" and "else".
interface Named
  fun name(): String

trait Foo[A: Any #read]
  fun f(a: A): String =>
    iftype A <: Named #read then
      let s: Stringable box = object is Stringable
        let _a: A = a
        fun string(): String iso^ => _a.name().clone()
      end
      s.string()
    else
      "else"
    end

class D is Named
  new create() => None
  fun name(): String => "D"

class C is Foo[D ref]
  new create() => None

class E is Foo[String val]
  new create() => None

actor Main
  new create(env: Env) =>
    env.out.print(C.f(D))
    env.out.print(E.f("s"))
