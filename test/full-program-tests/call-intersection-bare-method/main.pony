interface A1
  fun @m(x: U8): U8
  fun box one() => None

interface B1
  fun box two() => None

class C1
  new create() => None
  fun @m(x: U8): U8 => x + 1
  fun box one() => None
  fun box two() => None

primitive P1
  fun f(x: (B1 ref & A1 ref)): U8 => x.m(1)

interface A2
  fun @m(x: U8): U8
  fun box one() => None

interface B2
  fun @m(x: U8): U8
  fun box two() => None

class C2
  new create() => None
  fun @m(x: U8): U8 => x + 1
  fun box one() => None
  fun box two() => None

primitive P2
  fun f(x: (A2 val & B2 val)): U8 => x.m(1)

actor Main
  new create(env: Env) =>
    env.out.print(P1.f(C1).string())
    env.out.print(P2.f(recover val C2 end).string())
