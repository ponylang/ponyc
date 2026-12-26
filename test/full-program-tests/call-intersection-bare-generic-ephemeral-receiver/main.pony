// Only the method of TakesSource[S iso^] can take a Makes1 or a Makes2, not the
// one of TakesSource[S iso]. It has to be compiled whichever of the two types
// `ponyc` saw first. S1 and S2 are for the two orders.
class S1
class S2
class List[A: #any*]

interface Source[X: #any*]
  fun ref make(): List[X]

class Makes1
  fun ref make(): List[S1 iso^] => List[S1 iso^]

class Makes2
  fun ref make(): List[S2 iso^] => List[S2 iso^]

class Other

interface TakesOther
  fun @f[B: Other ref](): U32

interface TakesSource[X: #any*]
  fun @f[B: Source[X] ref](): U32
  fun g(): String

class Both[X: #any*] is (TakesSource[X] & TakesOther)
  fun @f[B: (Source[X] ref | Other ref)](): U32 => 7
  fun g(): String => "Both"

class OnlyOther is TakesOther
  fun @f[B: Other ref](): U32 => 1

class OnlySource[X: #any*] is TakesSource[X]
  fun @f[B: Source[X] ref](): U32 => 2
  fun g(): String => "OnlySource"

primitive Uses[X: #any*]
  fun apply(env: Env) =>
    let other: TakesOther = OnlyOther
    let both: (TakesSource[X] & TakesOther) = Both[X]
    let source: TakesSource[X] = OnlySource[X]
    env.out.print(both.g() + " " + source.g())

primitive Calls[X: #any*, B: Source[X] ref]
  fun apply(env: Env) =>
    let both: (TakesSource[X] & TakesOther) = Both[X]
    env.out.print(both.f[B]().string())

actor Main
  new create(env: Env) =>
    Uses[S1 iso](env)
    Calls[S1 iso^, Makes1 ref](env)
    Calls[S2 iso^, Makes2 ref](env)
    Uses[S2 iso](env)
