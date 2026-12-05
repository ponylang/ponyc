// Operators on a number whose type is an alias give the same results as on
// the number's own type, including signed division, remainder and shifts, and
// evaluate the left operand before the right one.
type MyI is I32
type MyI2 is MyI
type MyU is U8
type MyF is F64

actor Main
  new create(env: Env) =>
    let a: MyI2 = -7
    env.out.print("div " + (a / 2).string())
    env.out.print("rem " + (a % 3).string())
    env.out.print("lt " + (a < 1).string())
    env.out.print("shr " + (a >> 1).string())
    let u: MyU = 250
    env.out.print("unsigned div " + (u / 3).string())
    env.out.print("unsigned shr " + (u >> 1).string())
    env.out.print("gt " + (u > 3).string())
    let f: MyF = 1.5
    env.out.print("mul " + (f * 2).string())
    var x: MyI = 1
    env.out.print("left first " + (x + (x = 5)).string())
