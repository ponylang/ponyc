// T.f's default argument calls P.g()?, which can raise an error. A call that
// leaves the argument out has no ? to mark that error, so ponyc rejects the
// default argument. It reports the error once, in the trait, although two
// classes inherit f and Main calls f on both.
primitive P
  fun g(): U8 ? => error

trait T
  fun f(x: U8 = P.g()?): U8 => x

class A is T
class B is T

actor Main
  new create(env: Env) =>
    try
      env.out.print(A.f().string())
      env.out.print(B.f().string())
    end
