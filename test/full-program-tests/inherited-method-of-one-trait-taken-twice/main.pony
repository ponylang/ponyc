// Types that take a method of one trait more than once, that take a method that
// two traits give, or that are declared before the traits they take. Each line
// shows which method body runs.

trait val Num
  new val create()
  fun n(): U32

primitive P8 is Num
  fun n(): U32 => 8

primitive P16 is Num
  fun n(): U32 => 16

// _Replaces[P8]'s specialization always holds, so _Replaces[P8] doesn't give
// the f of _Written. _FromBoth takes that f only from _Written[P16].
// _PlainFromBoth is the same type, with that specialization written as the
// unguarded method. The two must behave the same. #7850 is about rejecting
// both, because they combine a body with an abstract declaration.
trait _Written[A: Num val]
  fun f(): U32 => 1

trait _Replaces[A: Num val] is _Written[A]
  fun f(): U32 iftype A <: P8

class _FromBoth is (_Written[P16] & _Replaces[P8])
  new create() => None

trait _PlainReplaces[A: Num val] is _Written[A]
  fun f(): U32

class _PlainFromBoth is (_Written[P16] & _PlainReplaces[P8])
  new create() => None

// _Between takes _Sets under two sets of type arguments. For each guard, one
// set gives the body and the other set gives an abstract declaration. #7850 is
// about rejecting _TakesBetween, which doesn't define f.
trait _Sets[P: Any #any, Q: Any #any, A: Num val, Z: Num val]
  fun f[X: P, Y: X, B: Num val](): U32 => 0
  fun f[X: P, Y: X, B: Num val](): U32
    iftype Z <: P16 and X <: P and Q <: X and B <: P8
  fun f[X: P, Y: X, B: Num val](): U32
    iftype X <: P and Q <: X and B <: A => A.create().n()
  fun f[X: P, Y: X, B: Num val](): U32
    iftype Z <: P8 and X <: P and Q <: X and B <: P16

trait _Between[P: Any #any] is
  (_Sets[P, P, P8, P8] & _Sets[P, P, P16, P16])
  fun f[X: P, Y: X, B: Num val](): U32 => 2

class _TakesBetween is _Between[String]
  new create() => None

// The class replaces the first specialization of both traits. The second one
// has a body only in _SecondHasBody.
trait _FirstHasBody[P, Q]
  fun f(): U32 => 11
  fun f(): U32 iftype Q <: P => 12
  fun f(): U32 iftype P <: Q

trait _SecondHasBody[P, Q]
  fun f(): U32
  fun f(): U32 iftype Q <: P => 22
  fun f(): U32 iftype P <: Q => 23

class _OwnSpecialization[Z: Any val, Y: Any val] is
  (_FirstHasBody[Z, Y] & _SecondHasBody[Z, Y])
  new create() => None
  fun f(): U32 iftype Y <: Z => 99

// _Related passes on the f of both traits. Num has a constructor, so a type
// parameter with that constraint only takes a concrete type argument. So the
// first specialization covers the second one in _Related, and the two bodies of
// the second one don't conflict. For each of the others, one trait has the body
// and the other is abstract. #7850 is about rejecting _TakesRelated for that,
// because it doesn't define f.
trait _RelatedOne[P, Q]
  fun f(): U32
  fun f(): U32 iftype Q <: P => 42
  fun f(): U32 iftype P <: Q => 43

trait _RelatedTwo[P, Q]
  fun f(): U32 => 51
  fun f(): U32 iftype Q <: P
  fun f(): U32 iftype P <: Q => 53

trait _Related[Z: Num val, Y: Num val] is
  (_RelatedOne[Z, Y] & _RelatedTwo[Z, Y])

class _TakesRelated[Z: Num val, Y: Num val] is _Related[Z, Y]
  new create() => None

// Each type is declared before the type that it takes. The guard is undecided
// in _Early and decided in _First.
class _First is _Early[P8]
  new create() => None

trait _Early[A: Num val] is _Late[A]

trait _Late[A: Num val]
  fun f(): U32 => 31
  fun f(): U32 iftype A <: P8 => 32

actor Main
  new create(env: Env) =>
    let literal =
      object is (_Written[P16] & _Replaces[P8])
      end
    env.out.print("from both " + _FromBoth.f().string())
    env.out.print("plain from both " + _PlainFromBoth.f().string())
    env.out.print("literal " + literal.f().string())
    env.out.print(
      "between P8 " + _TakesBetween.f[String, String, P8]().string())
    env.out.print(
      "between P16 " + _TakesBetween.f[String, String, P16]().string())
    env.out.print("own first " + _OwnSpecialization[P8, P8].f().string())
    env.out.print("own second " + _OwnSpecialization[P8, Num].f().string())
    env.out.print("own unguarded " + _OwnSpecialization[P8, P16].f().string())
    env.out.print("related first " + _TakesRelated[P8, P8].f().string())
    env.out.print("related unguarded " + _TakesRelated[P8, P16].f().string())
    env.out.print("early " + _First.f().string())
