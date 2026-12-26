// How the garbage collector traces an element depends on whether a K can be a
// T[Rec[X iso]]. Rec refers to itself, so the compiler can't decide that. It
// asks only in a program that takes the fallback in tracing, which G makes this
// one do.
class X
class G[A]
class Many[A: #any*]
type Rec[A: #any*] is (A | Many[Rec[A]])
trait T[A: #any*]

class K is T[Rec[X iso^]]

class L is T[Rec[X iso]]

actor Main
  let _array: Array[(T[Rec[X iso]] ref | K tag)] = _array.create()

  new create(env: Env) =>
    _array.push(K)
    _array.push(L)
    G[Two]
    G[Mid]
    G[Three]

// Two and Three are one type, but comparing them takes ponyc too many steps. It
// can compare each with Mid. A generic type with all three as its type argument
// makes the program take the fallback in tracing (takes_fallback in
// gentrace.c).
interface Mid
  fun turn(): Mid
  fun swap(): Mid

interface R5[V0, V1, V2, V3, V4]
  fun turn(): R5[V1, V2, V3, V4, V0]
  fun swap(): R5[V1, V0, V2, V3, V4]

interface R3[V0, V1, V2]
  fun turn(): R3[V1, V2, V0]
  fun swap(): R3[V1, V0, V2]

type Two is R5[U8, U16, U32, U64, U128]
type Three is R3[U8, U16, U32]
