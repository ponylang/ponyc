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

// The class replaces the first specialization of both traits. Both take the
// second one and the unguarded method from _Last.
trait _Unguarded
  fun f(): U32 => 11

trait _Last[P, Q] is _Unguarded
  fun f(): U32 iftype P <: Q => 23

trait _FirstOne[P, Q] is _Last[P, Q]
  fun f(): U32 iftype Q <: P => 12

trait _FirstTwo[P, Q] is _Last[P, Q]
  fun f(): U32 iftype Q <: P => 22

class _OwnSpecialization[Z: Any val, Y: Any val] is
  (_FirstOne[Z, Y] & _FirstTwo[Z, Y])
  new create() => None
  fun f(): U32 iftype Y <: Z => 99

// _Related passes on the f of both traits. Num has a constructor, so a type
// parameter with that constraint only takes a concrete type argument. So the
// first specialization covers the second one in _Related, and the two bodies of
// the second one don't conflict. _RelatedTwo takes the others from _RelatedOne.
trait _RelatedOne[P, Q]
  fun f(): U32 => 51
  fun f(): U32 iftype Q <: P => 42
  fun f(): U32 iftype P <: Q => 43

trait _RelatedTwo[P, Q] is _RelatedOne[P, Q]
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
    env.out.print("own first " + _OwnSpecialization[P8, P8].f().string())
    env.out.print("own second " + _OwnSpecialization[P8, Num].f().string())
    env.out.print("own unguarded " + _OwnSpecialization[P8, P16].f().string())
    env.out.print("related first " + _TakesRelated[P8, P8].f().string())
    env.out.print("related unguarded " + _TakesRelated[P8, P16].f().string())
    env.out.print("early " + _First.f().string())
