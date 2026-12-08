// P.f's default argument calls P.g()?, which raises. The call P.f() uses the
// default and has no ?, so the error it can raise isn't marked. Inside a try,
// that error would reach the else clause unseen, so ponyc rejects the call.
primitive P
  fun g(): U8 ? => error
  fun f(x: U8 = P.g()?): U8 => x

actor Main
  new create(env: Env) =>
    try env.out.print(P.f().string()) else env.out.print("caught") end
