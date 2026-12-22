trait val T1
  fun f(p: ((None, U8) | (String, U8))): String

trait val T2
  fun f(p: ((U32, U8) | (Bool, U8))): String

class val C is (T1 & T2)
  fun f(p: ((None | String | U32 | Bool), U8)): String =>
    let first = match p._1
      | None => "none"
      | let s: String => s
      | let u: U32 => u.string()
      | let b: Bool => b.string()
      end
    first + " " + p._2.string()

actor Main
  new create(env: Env) =>
    let a: T1 = C
    env.out.print(a.f((None, U8(1))))
    let b: T2 = C
    env.out.print(b.f((U32(9), U8(5))))
