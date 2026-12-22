// A generic primitive has one instance for each type, however the type is
// written. L1, L2 and L3 are one type. The type checker can compare L1 with
// each of the others, but not L2 with L3, because it stops after a number of
// nested levels. First, Second and Third are separate so that reach finds P[L2]
// first, then P[L1], then P[L3]. A bare lambda is a primitive too, but it has
// no instance that a program can use.

type Opt[X] is (X | None)
type L1 is (None | Array[L1])
type L2 is (None | Array[(None | Array[L2])])
type L3 is (None | Array[(None | Array[(None | Array[L3])])])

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
    let p2: Any val = P[L2]
    Second(env, p2)

primitive Second
  fun apply(env: Env, p2: Any val) =>
    let p1: Any val = P[L1]
    Third(env, p2, p1)

primitive Third
  fun apply(env: Env, p2: Any val, p1: Any val) =>
    let p3: Any val = P[L3]
    env.out.print((p1 is p2).string())
    env.out.print((p1 is p3).string())
    env.out.print((p2 is p3).string())
    env.out.print((p3 is P[L3]).string())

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
