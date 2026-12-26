// If the method of one member of an intersection takes more arguments than
// those of the others, or returns a more specific type, a partial application
// uses its default argument. For a union it's the other way around.
interface val A
  fun a()
  fun apply(x: U8 = 1): (String | None)
interface val B
  fun b()
  fun apply(x: String = "2"): (String | None)
interface val C
  fun c()
  fun apply(x: (U8 | U16) = U8(3)): (String | None)
interface val D
  fun d()
  fun apply(x: (U8 | None) = None): (String | Bool)
interface val E
  fun e()
  fun apply(x: (U8 | U16) = U8(5)): String
interface val F
  fun f()
  fun ref apply(x: U8 = 6): (String | None)
interface val G
  fun g()
  fun apply(x: U8 = 7): (String | Bool)

class val All
  fun a() => None
  fun b() => None
  fun c() => None
  fun d() => None
  fun e() => None
  fun f() => None
  fun g() => None
  fun apply(x: (U8 | U16 | String | None) = "class"): String => x.string()

actor Main
  let _env: Env

  new create(env: Env) =>
    _env = env
    let all: All = All
    abc(all)
    acb(all)
    cab(all)
    cba(all)
    ac(all)
    ca(all)
    union_first[All](all)
    union_swapped[All](all)
    union_last[All](all)
    not_callable(all)

  fun print(x: (String | None | Bool)) =>
    _env.out.print(x.string())

  // B's method takes other arguments, and that doesn't change which one of A
  // and C is more specific.
  fun abc(x: (A & B & C)) => print(x~apply()())
  fun acb(x: (A & C & B)) => print(x~apply()())
  fun cab(x: (C & A & B)) => print(x~apply()())
  fun cba(x: (C & B & A)) => print(x~apply()())
  fun ac(x: (A | C)) => print(x~apply()())
  fun ca(x: (C | A)) => print(x~apply()())

  // E's method is more specific than what A and D have in common.
  fun union_first[X: ((A | D) & E)](x: X) => print(x~apply()())
  fun union_swapped[X: ((D | A) & E)](x: X) => print(x~apply()())
  fun union_last[X: (E & (D | A))](x: X) => print(x~apply()())

  // F's method takes what A's takes, but the receiver can't call it.
  fun not_callable(x: (F & G & A)) => print(x~apply()())
