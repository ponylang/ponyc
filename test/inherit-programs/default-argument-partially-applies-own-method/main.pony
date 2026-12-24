// A default argument can partially apply its own method when the partial
// application supplies the parameter: the default argument isn't used there.
// Each line prints the value of one form.
primitive P
  fun positional(x: U8 = P~positional(1)()): U8 => x

  fun named(x: U8 = P~named(where x = 2)()): U8 => x

  fun later(x: U8 = 3, y: U8 = P~later(where y = 4)()): U8 => x + y

  fun after_required(x: U8, y: U8 = P~after_required(1, 2)()): U8 => x + y

  fun generic[A: Any val](x: U8 = P~generic[A](5)()): U8 => x

  fun in_iftype[A: Any val](
    x: U8 = iftype A <: U8 then P~in_iftype[A](6)() else 0 end)
    : U8
  =>
    x

class C
  let x: U8

  new create(x': U8 = C~create(7)().x) =>
    x = x'

actor Main
  new create(env: Env) =>
    env.out.print("positional " + P.positional().string())
    env.out.print("named " + P.named().string())
    env.out.print("later " + P.later().string())
    env.out.print("after_required " + P.after_required(4).string())
    env.out.print("generic " + P.generic[U8]().string())
    env.out.print("in_iftype " + P.in_iftype[U8]().string())
    env.out.print("constructor " + C.x.string())
