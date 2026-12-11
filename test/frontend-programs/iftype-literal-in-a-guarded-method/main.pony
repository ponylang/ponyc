// A method guard holds for the whole method, so a lambda or object literal
// in the guarded body keeps the guard's narrowing of A, and an iftype on a
// tuple subject in a literal's own text narrows A again. Expects "barbar",
// "no" and "qux".
trait val Bar
  fun bar(): String
trait val Qux
  fun qux(): String
primitive Baz is (Bar & Qux)
  fun bar(): String => "bar"
  fun qux(): String => "qux"

class W[A: Any val]
  new create() => None
  fun f(a: A): String => "no"
  fun f(a: A): String iftype A <: Bar =>
    let l = {()(a): String => a.bar()}
    let o = object
      let x: A = a
      fun apply(): String => x.bar()
    end
    l() + o()

primitive P
  fun g[A: Any val, B: Any val](a: A, b: B): String =>
    iftype A <: Bar then
      let o = object
        fun apply(y: Any val): String =>
          match y
          | let m: A =>
            iftype (A, B) <: (Qux, Any val) then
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
    env.out.print(W[Baz].f(Baz))
    env.out.print(W[U8].f(1))
    env.out.print(P.g[Baz, U8](Baz, 1))
