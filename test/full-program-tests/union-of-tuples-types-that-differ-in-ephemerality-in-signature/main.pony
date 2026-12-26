// K[C iso] and K[C iso^] differ only in a ^, and only the second is a Need. So
// a union of a (K[C iso^], U32) and a (Need, U32) is stored in place, and one
// with a K[C iso] is stored as a pointer. Each needs its own compiled code.
class C
  new iso create() => None

interface val Need
  fun f(): C iso

class val K[A: Any #any*]
  new val create() => None
  fun f(): A! => f()

primitive Push
  fun apply[X: Any val, T: Any val](a: Array[(X | T)], x: X) => a.push(x)

primitive First
  fun apply[X: Any val, T: Any val](x: X) =>
    Push[X, T](Array[(X | T)], x)

// Only the signature of Push says how its caller here stores the union.
primitive Second
  fun apply(env: Env) =>
    let a = Array[(Need, U32)]
    Push[(K[C iso^], U32), (Need, U32)](a, (K[C iso^], 22))
    try env.out.print(a(0)?._2.string()) end

primitive Both
  fun apply[X: Any val](x: X): Array[(X | (Need, U32))] =>
    let a = Array[(X | (Need, U32))]
    a.push(x)
    a

actor Main
  new create(env: Env) =>
    First[(K[C iso], U32), (Need, U32)]((K[C iso], 11))
    Second(env)
    let a = Both[(K[C iso], U32)]((K[C iso], 11))
    let b = Both[(K[C iso^], U32)]((K[C iso^], 22))
    env.out.print((a.size() + b.size()).string())
