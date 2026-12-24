use "sub"

class \c_api\ Adder
  let _n: I64

  new create(n: I64) => _n = n
  fun add(x: I64): I64 => _n + x

actor Main
  new create(env: Env) =>
    env.out.print(Sub.from_c(Adder(40), 2).string())
