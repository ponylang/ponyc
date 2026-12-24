// The eq of P takes only a Tr, and P isn't one. So the case P takes no value.
trait val Tr
primitive P
  fun eq(that: Tr val): Bool => this is that
  fun ne(that: Tr val): Bool => not eq(that)
class val Q is Tr

actor Main
  new create(env: Env) =>
    let x: (P | Tr val) = if env.args.size() > 9 then P else Q end
    match \exhaustive\ x
    | P => None
    | let q: Tr val => None
    end
