// S5, M5 and T5 are the same type, written with two interfaces that have the
// same methods. So are the unions here, and all of them have to be stored in
// place.

interface val S[A: Any #share]
  fun next(): A

interface val T[A: Any #share]
  fun next(): A

type S3 is S[S[S[U8]]]
type T3 is T[T[T[U8]]]
type S5 is S[S[S3]]
type M5 is S[S[T3]]
type T5 is T[T[T3]]

class val C[A: Any #share]
  let _a: A
  new val create(a: A) => _a = a
  fun next(): A => _a

primitive P
  fun apply[X: Any val](x: X): Array[(X | (M5, U32))] =>
    [as (X | (M5, U32)): x]

actor Main
  new create(env: Env) =>
    let s3: S3 = C[S[S[U8]]](C[S[U8]](C[U8](1)))
    let s5: S5 = C[S[S3]](C[S3](s3))
    let a = P[(S5, U32)]((s5, 77))
    let b: Array[((S5, U32) | (T5, U32))] = a
    let c: Array[(T5, U32)] = b
    try
      match b(0)?
      | (_, let n: U32) => env.out.print(n.string())
      end
      env.out.print(c(0)?._2.string())
      env.out.print(c(0)?._1.next().next().next().next().next().string())
    end
