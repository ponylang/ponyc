interface val AllowsFirst
  fun first()
interface val AllowsSecond
  fun second()
primitive OnlyFirst is AllowsFirst
  fun first() => None

interface UsesFirst
  fun one()
  fun f[T: AllowsFirst](t: T, a: U8, b: U8)
interface UsesSecond
  fun two()
  fun f[T: AllowsSecond](t: T, a: U8, b: U8)

primitive Inferred
  fun run(x: (UsesFirst val & UsesSecond val)) =>
    x.f(OnlyFirst where a = 1, b = 2)
    let p = x~f(OnlyFirst where a = 1)
    p(where b = 2)
