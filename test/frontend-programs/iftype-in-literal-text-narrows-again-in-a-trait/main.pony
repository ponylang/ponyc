// In a trait's default method and in a class, an iftype in an object
// literal's own text narrows A again, so `z: A` there is the inner
// narrowing, a Qux. Expects "qux", "noqux", "qux" and "noqux".
trait val Bar
  fun bar(): String
trait val Qux
  fun qux(): String
primitive Baz is (Bar & Qux)
  fun bar(): String => "bar"
  fun qux(): String => "qux"
primitive Only is Bar
  fun bar(): String => "only"

trait Foo[A: Any val]
  fun f(a: A): String =>
    iftype A <: Bar then
      let o = object
        fun apply(y: Any val): String =>
          match y
          | let m: A =>
            iftype A <: Qux then
              let z: A = m
              z.qux()
            else
              "noqux"
            end
          else
            "nomatch"
          end
      end
      o(a)
    else
      "none"
    end

class C is Foo[Baz]
class D is Foo[Only]

class K[A: Any val]
  new create() => None
  fun f(a: A): String =>
    iftype A <: Bar then
      let o = object
        fun apply(y: Any val): String =>
          match y
          | let m: A =>
            iftype A <: Qux then
              let z: A = m
              z.qux()
            else
              "noqux"
            end
          else
            "nomatch"
          end
      end
      o(a)
    else
      "none"
    end

actor Main
  new create(env: Env) =>
    env.out.print(C.f(Baz))
    env.out.print(D.f(Only))
    env.out.print(K[Baz].f(Baz))
    env.out.print(K[Only].f(Only))
