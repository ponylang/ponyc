// A generic primitive has one instance for each type, however the type is
// written. L1, L3 and L4 are one type. The compiler can compare L1 with each of
// the others, but not L3 with L4, because it stops after a number of nested
// levels. First, Second and Third are separate so that reach finds P[L3] first,
// then P[L1], then P[L4]. A bare lambda is a primitive too, but it has
// no instance that a program can use.

type Opt[X] is (X | None)
type L1 is (None | Array[L1])
type L3 is (None | Array[(None | Array[(None | Array[L3])])])
type L4 is
  (None | Array[(None | Array[(None | Array[(None | Array[L4])])])])

primitive P[A]

class val MakesBare[A]
  fun apply(): @{(A)} val => @{(x: A) => None } val

primitive Is[A, B]
  fun apply(): Bool =>
    let a: Any val = P[A]
    let b: Any val = P[B]
    a is b

primitive First
  fun apply(env: Env) =>
    let p3: Any val = P[L3]
    Second(env, p3)

primitive Second
  fun apply(env: Env, p3: Any val) =>
    let p1: Any val = P[L1]
    Third(env, p3, p1)

primitive Third
  fun apply(env: Env, p3: Any val, p1: Any val) =>
    let p4: Any val = P[L4]
    env.out.print((p1 is p3).string())
    env.out.print((p1 is p4).string())
    env.out.print((p3 is p4).string())
    env.out.print((p4 is P[L4]).string())

actor Main
  new create(env: Env) =>
    First(env)
    env.out.print((P[(String | None)] is P[(None | String)]).string())
    env.out.print(Is[(String | None), (None | String)]().string())
    env.out.print(Is[Opt[String], (None | String)]().string())
    env.out.print(Is[(String | None), (Array[U8] val | None)]().string())
    let bare1 = MakesBare[(U8 | None)]()
    let bare2 = MakesBare[(None | U8)]()
    bare1(U8(1))
    bare2(U8(1))
    env.out.print("called both bare lambdas")
