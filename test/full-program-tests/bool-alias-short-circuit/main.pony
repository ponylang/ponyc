// `and` skips its right side when the left side is false, and `or` skips it
// when the left side is true. This also holds when the left side's type is an
// alias of Bool.
type MyBool is Bool
type MyBool2 is MyBool

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    let f: MyBool = false
    let t: MyBool = true
    let f2: MyBool2 = false
    env.out.print("and " + (f and right()).string())
    env.out.print("or " + (t or right()).string())
    env.out.print("chained alias and " + (f2 and right()).string())
    env.out.print("deciding right and " + (t and right()).string())
    env.out.print("deciding right or " + (f or right()).string())
    env.out.print("chained alias or " + (f2 or right()).string())
    env.out.print("type argument and " + generic[MyBool](false).string())
    var b: MyBool = true
    env.out.print("left first " + (b and (b = false)).string())

  fun generic[B: Bool val](b: B): Bool =>
    b and right()

  fun right(): Bool =>
    _env.out.print("right side ran")
    true
