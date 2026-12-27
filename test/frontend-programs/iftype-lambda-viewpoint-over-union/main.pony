interface Named
  fun name(): String

class N is Named
  let _n: String
  new val create(n: String) => _n = n
  fun name(): String => _n

primitive Narrow
  fun apply[A: Any #read, B: N #read](a: A, b: B): String =>
    iftype A <: N val then
      let f = {(x: B->(A | None)): (B->A | None) => x}
      name(f(a)) + " " + name(f(None))
    else
      "not narrowed"
    end

  fun name(x: (N box | None)): String =>
    match x
    | let n: N box => n.name()
    else
      "none"
    end

actor Main
  new create(env: Env) =>
    env.out.print(Narrow[N val, N val](N("lambda"), N("b")))
    env.out.print(Narrow[U8, N val](0, N("b")))
