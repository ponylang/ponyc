interface Resize
  fun apply(width: U32, height: U32, depth: U32 = 7): U32

interface Scale
  fun apply(height: U32, width: U32, depth: U32 = 7): U32

class Box
  fun apply(a: U32, b: U32, c: U32 = 7): U32 => (a * 100) + (b * 10) + c

actor Main
  new create(env: Env) =>
    let x: (Resize & Scale) = Box
    let all = x~apply()
    env.out.print(all(1, 2).string())
    env.out.print(all(1, 2 where depth = 3).string())

    let named_bound = x~apply(where depth = 9)
    env.out.print(named_bound(1, 2).string())

    let first_bound = x~apply(4)
    env.out.print(first_bound(5).string())
