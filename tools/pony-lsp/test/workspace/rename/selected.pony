interface I1
  fun f(a: U8, b: U8 = 0)
  fun one()
interface I2
  fun f(a: U8)
  fun two()
primitive P
  fun apply(x: (I1 val & I2 val)) =>
    x.f(1 where b = 2)
    let p = x~f()
    p(1 where b = 2)

interface val Make
  new val create()

interface FirstName
  fun ref g[A: Any val](x: U8): (U8 | None)
  fun box one() => None

interface OtherName
  fun ref g[A: Make val](x: U8): (U8 | String)
  fun box two() => None

interface ThirdName
  fun ref g[A: Any val](x: U8): (U8 | String)
  fun box four() => None

interface UnionName
  fun ref g[A: Any val](x: U8): String
  fun box three() => None

primitive NamedArgument
  // OtherName's method can't take the type argument, so its parameter name
  // doesn't count.
  fun apply(x: ((FirstName & OtherName & ThirdName) | UnionName))
    : (U8 | String)
  =>
    x.g[Make val](where x = 3)

class TestGeneric
  fun ref update[A](index: A, value: U32) => None
  fun ref test() =>
    this(U32(1)) = 2

class ExplicitUpdate
  fun ref update(index: U32, value: U32) => None
  fun ref test() => this.update(where index = 3, value = 4)
