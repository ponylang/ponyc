// The eq of P takes only a Tr, and P isn't one. So the case P takes no value,
// and a P goes to the else that the compiler adds.
trait val Tr
  fun name(): String
primitive P
  fun eq(that: Tr val): Bool => this is that
  fun ne(that: Tr val): Bool => not eq(that)
class val Q is Tr
  let s: String
  new val create(s': String) => s = s'
  fun name(): String => s


actor Main
  let _env: Env
  new create(env: Env) =>
    _env = env
    f(Q("fine"))
    f(P)

  fun f(x: (P | Tr val)) =>
    match x
    | P => _env.out.print("p")
    | let q: Tr val => _env.out.print(q.name())
    end
