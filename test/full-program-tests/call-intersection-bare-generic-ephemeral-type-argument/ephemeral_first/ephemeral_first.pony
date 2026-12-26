class S
class Box[A: #any*]

interface TakesArray
  fun @f[B: Array[U8] ref](): U32

interface TakesBox[X: #any*]
  fun @f[B: Box[X] ref](): U32
  fun g(): String

class Both[X: #any*] is (TakesBox[X] & TakesArray)
  fun @f[B: (Box[X] ref | Array[U8] ref)](): U32 => 7
  fun g(): String => "Both"

class OnlyArray is TakesArray
  fun @f[B: Array[U8] ref](): U32 => 1

class OnlyBox[X: #any*] is TakesBox[X]
  fun @f[B: Box[X] ref](): U32 => 2
  fun g(): String => "OnlyBox"

primitive EphemeralFirst
  fun apply(env: Env) =>
    uses(env)
    calls(env)

  fun uses(env: Env) =>
    let array: TakesArray = OnlyArray
    let both: (TakesBox[S iso^] & TakesArray) = Both[S iso^]
    let boxes: TakesBox[S iso^] = OnlyBox[S iso^]
    env.out.print(both.g() + " " + boxes.g())

  fun calls(env: Env) =>
    let both: (TakesBox[S iso] & TakesArray) = Both[S iso]
    env.out.print(both.f[Box[S iso] ref]().string())
