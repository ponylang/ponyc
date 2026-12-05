// A value whose type is an intersection that holds a machine word is a boxed
// machine word. An inlined builtin operator and an FFI machine word parameter
// both use the value as a machine word, so the value has to be unboxed.
use @abs[I32](x: I32)
use @labs[I64](x: I64)
use @sqrt[F64](x: F64)
use @memcmp[I32](a: Any tag, b: Any tag, n: USize)

primitive Generic
  fun add[A: (Integer[A] val & Unsigned)](a: A, b: (A & Any val)): A =>
    a + b

actor Main
  new create(env: Env) =>
    let x: (U32 & Any val) = 7
    let w: U32 = 1
    let big: U32 = 30
    env.out.print("add " + (w + x).string())
    env.out.print("div " + (big / x).string())
    env.out.print("rem " + (big % x).string())
    env.out.print("compare " + (U32(3) < x).string())
    env.out.print("shl " + (w << x).string())
    env.out.print("shr " + (U32(256) >> x).string())
    env.out.print("bit and " + (U32(5) and x).string())
    env.out.print("bit or " + (U32(8) or x).string())
    env.out.print("bit xor " + (U32(5) xor x).string())
    env.out.print("generic " + Generic.add[U32](w, x).string())
    // With the intersection on the left, the operator is a method call.
    env.out.print("left " + (x + w).string())

    let t: (Bool & Any val) = true
    let yes = env.args.size() > 0
    env.out.print("constant and " + (true and t).string())
    env.out.print("and " + (yes and t).string())
    env.out.print("or " + ((not yes) or t).string())
    env.out.print("xor " + (yes xor t).string())
    // The right side of `and` runs only when the left side is true.
    env.out.print("short circuit " + ((not yes) and _Loud(env, t)).string())

    let i: (I32 & Any val) = -3
    env.out.print("ffi I32 " + @abs(i).string())
    let l: (I64 & Any val) = -7
    env.out.print("ffi I64 " + @labs(l).string())
    let f: (F64 & Any val) = 4.0
    env.out.print("ffi F64 " + @sqrt(f).string())
    // An object parameter takes the box itself.
    env.out.print("ffi object " + @memcmp(x, x, 0).string())

primitive _Loud
  fun apply(env: Env, b: (Bool & Any val)): (Bool & Any val) =>
    env.out.print("right side ran")
    b
