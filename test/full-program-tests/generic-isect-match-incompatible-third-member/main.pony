// With (TQ ref, TO ref, TM val), G's pattern (T & U & V) has incompatible
// capabilities and can't match; with (TQ ref, TO ref, TM box) it can.
trait TQ
  fun ref set(n: U64)
trait TO
trait TM
  fun val get(): U64

class C is (TQ & TO & TM)
  var _n: U64 = 0
  fun ref set(n: U64) => _n = n
  fun val get(): U64 => _n

class G[T, U, V]
  new create() => None

  fun f(a: Any iso, env: Env) =>
    match (consume a)
    | let y: (T & U & V) => env.out.print("matched")
    else
      env.out.print("nomatch")
    end

actor Main
  new create(env: Env) =>
    G[TQ ref, TO ref, TM val].f(recover iso C end, env)
    G[TQ ref, TO ref, TM box].f(recover iso C end, env)
