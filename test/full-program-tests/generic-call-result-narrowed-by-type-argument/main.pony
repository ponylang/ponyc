// G[Hi box] calls get() through its type parameter A, whose constraint HasGet
// declares get(): (U64 | None); Hi's get() returns the narrower U64. The call
// is typed (U64 | None), so the U64 Hi returns must be converted. Expects "7"
// from the local and "u64 7" from the match.
interface HasGet
  fun get(): (U64 | None)

class Hi
  new create() => None
  fun get(): U64 => 7

class G[A: HasGet box]
  fun f(x: A): String =>
    let v: (U64 | None) = x.get()
    v.string()

  fun g(x: A): String =>
    match x.get()
    | let n: U64 => "u64 " + n.string()
    | None => "none"
    end

actor Main
  new create(env: Env) =>
    env.out.print(G[Hi box].f(Hi))
    env.out.print(G[Hi box].g(Hi))
