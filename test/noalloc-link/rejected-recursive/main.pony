// ponyc's check of whether Q and QQ are subtypes of I stops at the limit for
// recursive types, so it doesn't record them as subtypes. It takes 12 steps
// until the type arguments are in the same order again.
primitive P1
primitive P2
primitive P3
primitive P4
primitive R1
primitive R2
primitive R3

interface J
  fun f(): J
  fun o(): USize

interface I[X, Y, Z]
  fun f(): I[Y, Z, X]
  fun o(): USize

class Q[A, B, C, D]
  fun f(): Q[B, C, D, A] => Q[B, C, D, A]

  fun \noinline\ o(): USize => Keep(Array[U8].init(0, 100))

class QQ[A, B, C, D]
  fun f(): QQ[B, C, D, A] => QQ[B, C, D, A]

  fun \noinline\ o(): USize => Keep(Array[U8].init(0, 200))

primitive Keep
  fun \noinline\ apply(a: Array[U8]): USize => a.size()

primitive Callers
  fun \noalloc\ call(q: Q[P1, P2, P3, P4], p: QQ[P1, P2, P3, P4], n: USize)
    : USize
  =>
    if n > 3 then
      _call[Q[P1, P2, P3, P4]](q)
    else
      _call[QQ[P1, P2, P3, P4]](p)
    end

  fun _call[Z: J ref](z: Z): USize =>
    let i: I[R1, R2, R3] = z
    _run(i)

  fun \noinline\ _run(i: I[R1, R2, R3]): USize => i.o()

actor Main
  new create(env: Env) =>
    let q: Q[P1, P2, P3, P4] ref = Q[P1, P2, P3, P4]
    let p: QQ[P1, P2, P3, P4] ref = QQ[P1, P2, P3, P4]
    env.out.print((q.o() + p.o()).string())
    env.out.print(Callers.call(q, p, env.args.size()).string())
