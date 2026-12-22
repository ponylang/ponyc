interface Named
  fun name(): String

class N is Named
  let _n: String
  new val create(n: String) => _n = n
  fun name(): String => _n

primitive Narrow
  fun apply[A: Any #read, B: Any #read](a: A, b: B): String =>
    iftype A <: N val then
      let f = {(x: B->(A | None)): String =>
        match x
        | let n: N val => n.name()
        else
          "none"
        end
      }
      f(a) + " " + f(None)
    else
      "not narrowed"
    end

actor Main
  new create(env: Env) =>
    env.out.print(Narrow[N val, U8](N("lambda"), 0))
    env.out.print(Narrow[U8, U8](0, 0))
