// A trait takes a method from two traits, or from one trait under two sets of
// type arguments. The default argument has the same text in both, but can have
// another value. The call goes through the trait, and runs the default argument
// of the object's own method.
//
// _TwoSetsC and _OwnG have methods of their own, with the default 0. Their
// lines show only that the traits can be combined. The other classes take the
// method and its default. There, a specialization whose guard always holds must
// behave like an unguarded method: each line has the value of its "plain" line,
// if it has one.

trait val Num
  new val create()
  fun n(): U32

primitive P8 is Num
  fun n(): U32 => 8

primitive P16 is Num
  fun n(): U32 => 16

trait _Base[A: Num val]
  fun f(x: U32 = A.create().n()): U32 => x

trait _Guarded[A: Num val] is _Base[A]
  fun f(x: U32 = A.create().n()): U32 iftype A <: P8

trait _Plain[A: Num val] is _Base[A]
  fun f(x: U32 = A.create().n()): U32

trait _GuardedFirst is (_Guarded[P8] & _Base[P16])
trait _PlainFirst is (_Plain[P8] & _Base[P16])
trait _GuardedLast is (_Base[P16] & _Guarded[P8])
trait _PlainLast is (_Base[P16] & _Plain[P8])

// _Guarded16[A] takes _Base[P16], but its own f has A's default.
trait _Guarded16[A: Num val] is _Base[P16]
  fun f(x: U32 = A.create().n()): U32 iftype A <: P8

trait _Plain16[A: Num val] is _Base[P16]
  fun f(x: U32 = A.create().n()): U32

trait _GuardedSame is (_Guarded16[P8] & _Base[P8])
trait _PlainSame is (_Plain16[P8] & _Base[P8])

// Neither set of type arguments gives a body.
trait _Abstract[A: Num val]
  fun f(x: U32 = A.create().n()): U32

trait _TwoSets is (_Abstract[P8] & _Abstract[P16])

class _GuardedFirstC is _GuardedFirst
  new create() => None

class _PlainFirstC is _PlainFirst
  new create() => None

class _GuardedLastC is _GuardedLast
  new create() => None

class _PlainLastC is _PlainLast
  new create() => None

class _GuardedSameC is _GuardedSame
  new create() => None

class _PlainSameC is _PlainSame
  new create() => None

class _TwoSetsC is _TwoSets
  new create() => None
  fun f(x: U32 = 0): U32 => x

// In _CoveredN the last guard always holds, so the unguarded g can't run. In
// _CoveredFirst the guard before it covers it. The unguarded g still can't run.
trait _Covered[P: Any #share, Q: Any #share, A: Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => None
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X => x
  fun g[X: P](x: U32 = A.create().n()): U32 iftype X <: Any val => x

trait _CoveredN[P: Any val, A: Num val] is _Covered[P, P, A]

trait _PlainCovered[P: Any #share, Q: Any #share, A: Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None)
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X => x

trait _Other[P: Any #share, Q: Any #share, A: Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => x
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X

trait _CoveredFirst is (_CoveredN[U8, P8] & _Other[U8, U8, P16])
trait _PlainCoveredFirst is (_PlainCovered[U8, U8, P8] & _Other[U8, U8, P16])

// This takes _Other's g under two sets of type arguments.
trait _CoveredTwoSets is (_Other[U8, U8, P8] & _CoveredFirst)

// The unguarded g has no body in _CoveredLast.
trait _Third[P: Any #share, Q: Any #share, A: Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None)
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X

trait _CoveredLast is (_Third[U8, U8, P16] & _CoveredN[U8, P8])

// Each of these takes one trait directly and through another trait. In _NoBodyN
// and _HasBodyN the last guard always holds, so the unguarded g has no body
// there. The plain ones leave that specialization out.
trait _NoBody[P: Any #share, Q: Any #share, A: Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None)
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X
  fun g[X: P](x: U32 = A.create().n()): U32 iftype X <: Any val => x

trait _NoBodyN[P: Any val, A: Num val] is _NoBody[P, P, A]
trait _ThirdN[P: Any val, A: Num val] is _Third[P, P, A]
trait _Direct is (_NoBody[U8, U8, P16] & _NoBodyN[U8, P8])
trait _PlainDirect is (_Third[U8, U8, P16] & _ThirdN[U8, P8])

trait _HasBody[P: Any #share, Q: Any #share, A: Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => x
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X
  fun g[X: P](x: U32 = A.create().n()): U32 iftype X <: Any val => x

trait _HasBodyN[P: Any val, A: Num val] is _HasBody[P, P, A]
trait _OtherN[P: Any val, A: Num val] is _Other[P, P, A]
trait _Through is (_HasBodyN[U8, P8] & _HasBody[U8, U8, P16])
trait _PlainThrough is (_OtherN[U8, P8] & _Other[U8, U8, P16])

// The unguarded g has no body in _Between, and its default comes from the first
// trait there. _Far's class takes that default with _Between's g.
trait _Always[P: Any #share, Q: Any #share, A: Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => None
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X => x
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype X <: Any val => x

trait _AlwaysN[P: Any val, A: Num val] is _Always[P, P, A]
trait _Between[P: Any val, A: Num val] is
  (_AlwaysN[P, P8] & _Third[P, P, A])
trait _Far is (_Third[U8, U8, P16] & _Between[U8, P16])
trait _PlainBody[P: Any #share, Q: Any #share, A: Num val]
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) => x
  fun g[X: P](x: U32 = A.create().n()): (U32 | None) iftype Q <: X => x

trait _PlainBodyN[P: Any val, A: Num val] is _PlainBody[P, P, A]
trait _PlainBetween[P: Any val, A: Num val] is
  (_PlainBodyN[P, P8] & _Third[P, P, A])
trait _PlainFar is (_Third[U8, U8, P16] & _PlainBetween[U8, P16])

// _SecondNoBody has _Third's g, and gets _NoBody's only as the second one. So
// _LastNoBody's g, which is _NoBody's, doesn't come through _SecondNoBody.
trait _SecondNoBody is (_Third[U8, U8, P16] & _NoBody[U8, U8, P16])
trait _LastNoBody is (_SecondNoBody & _NoBodyN[U8, P8])

class _OwnG[Z: U8] is
  (_Direct & _PlainDirect & _Through & _PlainThrough & _LastNoBody)
  new create() => None
  fun g[X: U8](x: U32 = 0): (U32 | None) => None
  fun g[X: U8](x: U32 = 0): (U32 | None) iftype Z <: X => x

class _CoveredC is _CoveredFirst
  new create() => None

class _PlainCoveredC is _PlainCoveredFirst
  new create() => None

class _CoveredTwoSetsC is _CoveredTwoSets
  new create() => None

class _CoveredLastC is _CoveredLast
  new create() => None

class _FarC is _Far
  new create() => None

class _PlainFarC is _PlainFar
  new create() => None

actor Main
  new create(env: Env) =>
    let guarded_first: _GuardedFirst = _GuardedFirstC
    let plain_first: _PlainFirst = _PlainFirstC
    let guarded_last: _GuardedLast = _GuardedLastC
    let plain_last: _PlainLast = _PlainLastC
    let guarded_same: _GuardedSame = _GuardedSameC
    let plain_same: _PlainSame = _PlainSameC
    let two_sets: _TwoSets = _TwoSetsC
    env.out.print("guarded first " + guarded_first.f().string())
    env.out.print("plain first " + plain_first.f().string())
    env.out.print("guarded last " + guarded_last.f().string())
    env.out.print("plain last " + plain_last.f().string())
    env.out.print("guarded same " + guarded_same.f().string())
    env.out.print("plain same " + plain_same.f().string())
    env.out.print("two sets " + two_sets.f().string())

    let covered: _CoveredFirst = _CoveredC
    let plain_covered: _PlainCoveredFirst = _PlainCoveredC
    env.out.print("covered " + covered.g[U8]().string())
    env.out.print("plain covered " + plain_covered.g[U8]().string())

    let covered_two_sets: _CoveredTwoSets = _CoveredTwoSetsC
    env.out.print("covered two sets " + covered_two_sets.g[U8]().string())

    let covered_last: _CoveredLast = _CoveredLastC
    env.out.print("covered last " + covered_last.g[U8]().string())

    let direct: _Direct = _OwnG[U8]
    let plain_direct: _PlainDirect = _OwnG[U8]
    let through: _Through = _OwnG[U8]
    let plain_through: _PlainThrough = _OwnG[U8]
    env.out.print("direct " + direct.g[U8]().string())
    env.out.print("plain direct " + plain_direct.g[U8]().string())
    env.out.print("through " + through.g[U8]().string())
    env.out.print("plain through " + plain_through.g[U8]().string())

    let far_class = _FarC
    let far: _Far = far_class
    let plain_far_class = _PlainFarC
    let plain_far: _PlainFar = plain_far_class
    env.out.print("far " + far.g[U8]().string())
    env.out.print("far class " + far_class.g[U8]().string())
    env.out.print("plain far " + plain_far.g[U8]().string())
    env.out.print("plain far class " + plain_far_class.g[U8]().string())

    let last_no_body: _LastNoBody = _OwnG[U8]
    env.out.print("last no body " + last_no_body.g[U8]().string())
