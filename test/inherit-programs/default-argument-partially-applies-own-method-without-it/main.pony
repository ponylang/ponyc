// A default argument can't partially apply its own method without the parameter,
// because that uses the default argument. In `outside`, the argument is for the
// result of the partial application and not for the partial application.
primitive P
  fun without(x: U8 = P~without()()): U8 => x

  fun outside(x: U8 = P~outside()(1)): U8 => x

actor Main
  new create(env: Env) =>
    P.without()
    P.outside()
