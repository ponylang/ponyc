interface val HasNeg
  fun neg(): Any val

interface val HasNot
  fun op_not(): Any val

primitive NotANumber
  fun neg(): Any val => None
  fun op_not(): Any val => None

actor Main
  // Don't name a number type in this constructor. The compiler could then reach
  // that type before the interface methods. This program tests number types
  // that it reaches after them.
  new create(env: Env) =>
    let n: HasNeg = NotANumber
    n.neg()
    let b: HasNot = NotANumber
    b.op_not()
    Numbers(env)

primitive Show
  fun apply(env: Env, name: String, n: HasNeg, expected: String) =>
    _Check(env, name, n.neg(), expected)

primitive ShowNot
  fun apply(env: Env, name: String, n: HasNot, expected: String) =>
    _Check(env, name, n.op_not(), expected)

primitive _Check
  fun apply(env: Env, name: String, actual: Any val, expected: String) =>
    match actual
    | let s: Stringable =>
      let text: String = s.string()
      env.out.print(name + if text == expected then " ok" else " " + text end)
    else
      env.out.print(name + " is not Stringable")
    end

primitive Numbers
  fun apply(env: Env) =>
    Show(env, "I8", I8(1), "-1")
    Show(env, "I16", I16(1), "-1")
    Show(env, "I32", I32(1), "-1")
    Show(env, "I64", I64(1), "-1")
    Show(env, "I128", I128(1), "-1")
    Show(env, "ILong", ILong(1), "-1")
    Show(env, "ISize", ISize(1), "-1")
    Show(env, "U8", U8(1), U8.max_value().string())
    Show(env, "U16", U16(1), U16.max_value().string())
    Show(env, "U32", U32(1), U32.max_value().string())
    Show(env, "U64", U64(1), U64.max_value().string())
    Show(env, "U128", U128(1), U128.max_value().string())
    Show(env, "ULong", ULong(1), ULong.max_value().string())
    Show(env, "USize", USize(1), USize.max_value().string())
    Show(env, "F32", F32(1), "-1")
    Show(env, "F64", F64(1), "-1")
    ShowNot(env, "Bool", true, "false")
