use l = "lib"

trait D01S1[A] is l.D01T0[A]

trait D01S2[A] is D01S1[A]

class D01C[A] is D01S2[A]
  fun g(x: U8 = 10): U8 => x
  fun g(x: U8 = 20): U8 iftype A <: U8 => x

primitive D01Run
  fun apply(env: Env) =>
    let a: D01S2[U8] = D01C[U8]
    let b: D01S2[String] = D01C[String]
    let c: D01S1[U8] = D01C[U8]
    _P(env,
      "default-argument-abstract-method-group-through-subtrait-chain",
      a.g().string())
    _P(env,
      "default-argument-abstract-method-group-through-subtrait-chain",
      b.g().string())
    _P(env,
      "default-argument-abstract-method-group-through-subtrait-chain",
      c.g().string())

interface D02I1 is l.D02I0

interface D02I2 is D02I1

class D02E
  fun h(y: U8 = 9): U8 => y

primitive D02Run
  fun apply(env: Env) =>
    let i1: D02I1 = D02E
    let i2: D02I2 = D02E
    _P(env,
      "default-argument-abstract-method-through-interface-chain",
      i1.h().string())
    _P(env,
      "default-argument-abstract-method-through-interface-chain",
      i2.h().string())

trait D03G1 is l.D03G0[U16]

trait D03G2 is D03G1

class D03F is D03G2
  fun m(x: U16 = 9): U16 => x

primitive D03Run
  fun apply(env: Env) =>
    let g1: D03G1 = D03F
    let g2: D03G2 = D03F
    _P(env,
      "default-argument-abstract-method-type-argument-default-through-subtrait",
      g1.m().string())
    _P(env,
      "default-argument-abstract-method-type-argument-default-through-subtrait",
      g2.m().string())

primitive D24Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-inherited-default-value-uses-lib-type",
      D24Bar.make())

primitive D24Helper
  fun name(): String => "main.Helper (wrong)"

class D24Bar is l.D24Foo

class D35C is l.D35T

primitive D35Run
  fun apply(env: Env) =>
    _P(env,
      "default-argument-lambda-using-lib-type-called",
      D35C.show("c"))

class D36C is l.D36T

primitive D36Run
  fun apply(env: Env) =>
    let t: l.D36T = D36C
    _P(env,
      "default-argument-lambda-using-lib-type-via-trait",
      t.show("c"))
