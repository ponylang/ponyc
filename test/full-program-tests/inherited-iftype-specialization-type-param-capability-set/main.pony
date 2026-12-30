use @pony_exitcode[None](code: I32)

// The compiler drops an inherited specialization when earlier guards cover its
// guard. A class's own specialization replaces an inherited one that matches
// the same types. Neither is an error, so a wrong comparison of two guards can
// run the wrong method with no error.

class C
interface Empty
type Id[X: C #any] is X

trait T[A, P, Q]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: P => 1
  fun f(): U8 iftype A <: Q => 2

// Z can be C ref, so A <: Z doesn't cover A <: C val.
class Read[Z: C #read, A: C #read] is T[A, Z, C val]

// Z can be C iso, and Z! is then C tag, so A <: Z doesn't cover A <: Z!.
class Alias[Z: C #send, A: C #send] is T[A, Z, Z!]

class Unrelated[Z: C #read, W: C #read, A: C #read] is T[A, Z, W]

// W can differ from Z, so the class's own f goes in front of both inherited
// ones and replaces neither.
class OwnUnrelated[Z: C #read, W: C #read, A: C #read] is T[A, C val, Z]
  fun f(): U8 iftype A <: W => 4

// C is a class, so a type parameter bounded by Z has Z's type argument. In each
// class from OwnBounded to OwnBoundTogether, the class's own f replaces the
// inherited one for Q. It runs only when A <: C val doesn't match.
class OwnBounded[Z: C #read, Y: Z, A: C #read] is T[A, C val, Z]
  fun f(): U8 iftype A <: Y => 4

class OwnBound[Z: C #read, Y: Z, A: C #read] is T[A, C val, Y]
  fun f(): U8 iftype A <: Z => 4

class OwnSharedBound[Z: C #read, X: Z, Y: Z, A: C #read] is T[A, C val, X]
  fun f(): U8 iftype A <: Y => 4

class OwnBoundedTwice[Z: C #read, Y: Z, X: Y, A: C #read] is T[A, C val, Z]
  fun f(): U8 iftype A <: X => 4

class OwnAliasBounded[Z: C #read, Y: Id[Z], A: C #read] is T[A, C val, Z]
  fun f(): U8 iftype A <: Y => 4

class OwnIntersectionBounded[Z: C #read, Y: (Z & Empty #read), A: C #read]
  is T[A, C val, Z]
  fun f(): U8 iftype A <: Y => 4

// Z! is Z, because Z can't be C iso or C trn.
class OwnAliasedBound[Z: C #read, Y: Z!, A: C #read] is T[A, C val, Z]
  fun f(): U8 iftype A <: Y => 4

// X's type argument has to be Z's and W's.
class OwnBoundTogether[Z: C #read, W: C #read, X: (Z & W), A: C #read]
  is T[A, C val, Z]
  fun f(): U8 iftype A <: W => 4

// The class's own f replaces the inherited one for Y. The one for Z can't run.
class OwnReplacesFirst[Z: C #read, Y: Z, A: C #read] is T[A, Y, Z]
  fun f(): U8 iftype A <: Z => 4

// The second inherited f can't run, and that isn't an error in the class.
class OwnBeforeShared[Z: C #read, Y: Z, A: C #read] is T[A, Y, Z]
  fun f(): U8 iftype A <: C val => 4

class OwnBeforeSiblings[Z: C #read, X: Z, Y: Z, A: C #read] is T[A, X, Y]
  fun f(): U8 iftype A <: C val => 4

trait FirstOrNone[A, P, Q]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: (P | None) => 1
  fun f(): U8 iftype A <: Q => 2

// The inherited f for Q can't run, so the class's own doesn't take its place,
// and goes in front.
class OwnBeforeUnreached[Z: C #read, Y: Z, A: Any #any]
  is FirstOrNone[A, Y, Z]
  fun f(): U8 iftype A <: Z => 4

trait SecondOrNone[A, P, Q]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: P => 1
  fun f(): U8 iftype A <: None => 5
  fun f(): U8 iftype A <: Q or A <: None => 2

// The first two guards together cover the last one, which isn't an error in the
// class.
class OwnBeforeCoveredTogether[Z: C #read, Y: Z, A: Any #any]
  is SecondOrNone[A, Y, Z]
  fun f(): U8 iftype A <: Z => 4

trait FirstOrNoneAbstract[A, P, Q] is FirstOrNone[A, P, Q]
  fun f(): U8 iftype A <: Q

// The inherited f for Q can't run, so it doesn't need a body.
class Unreached[Z: C #read, Y: Z, A: Any #any]
  is FirstOrNoneAbstract[A, Y, Z]

class OwnBeforeUnreachedAbstract[Z: C #read, Y: Z, A: Any #any]
  is FirstOrNoneAbstract[A, Y, Z]
  fun f(): U8 iftype A <: Z => 4

trait Always[P, Q]
  fun f(): U8 => 3
  fun f(): U8 iftype Q <: P => 1
  fun f(): U8 iftype P <: Q

// The guard Y <: Z always holds, and that f still can't run.
class UnreachedAlways[Z: C #read, Y: Z] is Always[Y, Z]

// Only the f for Q isn't FirstOrNone's.
trait OtherForQ[A, P, Q] is FirstOrNone[A, P, Q]
  fun f(): U8 iftype A <: Q => 6

// The f for Z can't run, so its two bodies don't make f ambiguous. The order of
// the two traits doesn't matter.
class UnreachedAndAnother[Z: C #read, Y: Z, A: Any #any]
  is (FirstOrNone[A, Y, Z] & OtherForQ[A, Y, Z])

class UnreachedAbstractAndAnother[Z: C #read, Y: Z, A: Any #any]
  is (FirstOrNoneAbstract[A, Y, Z] & OtherForQ[A, Y, Z])

class AnotherAndUnreached[Z: C #read, Y: Z, A: Any #any]
  is (OtherForQ[A, Y, Z] & FirstOrNone[A, Y, Z])

class OwnUnreachedAndAnother[Z: C #read, Y: Z, A: Any #any]
  is (FirstOrNone[A, Y, Z] & OtherForQ[A, Y, Z])
  fun f(): U8 iftype A <: Z => 4

class OwnAnotherAndUnreached[Z: C #read, Y: Z, A: Any #any]
  is (OtherForQ[A, Y, Z] & FirstOrNone[A, Y, Z])
  fun f(): U8 iftype A <: Z => 4

// Only FirstOrNone has a body for the f for Z. That f can't run, so this isn't
// an error.
class AbstractAndUnreached[Z: C #read, Y: Z, A: Any #any]
  is (FirstOrNoneAbstract[A, Y, Z] & FirstOrNone[A, Y, Z])

class UnreachedAndAbstract[Z: C #read, Y: Z, A: Any #any]
  is (FirstOrNone[A, Y, Z] & FirstOrNoneAbstract[A, Y, Z])

trait AlwaysWithBody[P, Q]
  fun f(): U8
  fun f(): U8 iftype Q <: P => 1
  fun f(): U8 iftype P <: Q => 2

// The guard Y <: Z always holds, so its f overrides the abstract default as a
// trailing fallback.
class AlwaysDefault[Z: C #read, Y: Z] is AlwaysWithBody[Y, Z]

class AlwaysDefaultUnderBound[Z: C #read, Y: Z, A: Z] is NoDefaultFor[A, Y, Z]

trait NoDefaultFor[A, P, Q]
  fun f(): U8
  fun f(): U8 iftype A <: P => 1
  fun f(): U8 iftype A <: Q => 2

trait Unguarded
  fun f(): U8 => 3

trait Second[A, Q, R] is Unguarded
  fun f(): U8 iftype A <: Q => 2

trait WithExtra[A, P, Q, R] is Second[A, Q, R]
  fun f(): U8 iftype A <: P => 1

trait Three[A, P] is Unguarded
  fun f(): U8 iftype A <: P

// The f for Y can't run, so it isn't an error that it comes from Second with
// two sets of type arguments.
class OwnTwoSets[Z: C #read, Y: Z, A: Any #any]
  is (Three[A, Z] & WithExtra[A, Z, Y, U8] & WithExtra[A, Z, Y, U16])
  fun f(): U8 iftype A <: Z => 4

trait Partial[A, P, Q]
  fun f(): U8 ? => error
  fun f(): U8 iftype A <: P ? =>
    if false then error end
    1
  fun f(): U8 iftype A <: Q ?

// The f for Z is partial and has no body. That isn't an error, because it can't
// run.
class UnreachedPartial[Z: C #read, Y: Z, A: C #read] is Partial[A, Y, Z]
  fun apply(): U8 => try f()? else 3 end

trait Middle[Z: C #read, Y: Z, A: Any #any] is FirstOrNoneAbstract[A, Y, Z]

// The f for Z also can't run in a class that inherits it through Middle.
class UnreachedThroughMiddle[Z: C #read, Y: Z, A: Any #any] is Middle[Z, Y, A]

trait Base[A, P, Q]
  fun f(): U8 => 3

trait Left[A, P, Q] is Base[A, P, Q]
  fun f(): U8 iftype A <: Q => 2

trait LeftFirst[A, P, Q] is Left[A, P, Q]
  fun f(): U8 iftype A <: P => 1

trait Right[A, P, Q] is Base[A, P, Q]
  fun f(): U8 iftype A <: Q => 12

trait RightFirst[A, P, Q] is Right[A, P, Q]
  fun f(): U8 iftype A <: P => 11

// The f for Y is ambiguous without the class's own. The f for Z can't run, so
// its two bodies aren't an error.
class OwnFromTwoTraits[Z: C #read, Y: Z, A: C #read]
  is (LeftFirst[A, Y, Z] & RightFirst[A, Y, Z])
  fun f(): U8 iftype A <: Y => 4

trait Narrower[A, P, Q] is Base[A, P, Q]
  fun f(): U8 iftype A <: Q and A <: Empty box => 6

trait NarrowerFirst[A, P, Q] is Narrower[A, P, Q]
  fun f(): U8 iftype A <: P => 5

// LeftFirst's f for Z can't run, so it doesn't make the inherited f after it an
// error.
class OwnBeforeNarrower[Z: C #read, Y: Z, A: C #read]
  is (LeftFirst[A, Y, Z] & NarrowerFirst[A, Y, Z])
  fun f(): U8 iftype A <: Y => 4

interface Get[X: Any #any]
  fun box get(): X

// The type parameters are in a viewpoint.
class OwnViewpoint[Z: C #read, Y: Z, W: C #read, A: Any #any]
  is T[A, Get[Get[C val] val] val, Get[W->Get[Z] ref] val]
  fun f(): U8 iftype A <: Get[W->Get[Y] ref] val => 4

class Holder[X: Any #any]

// The type parameters are in W's constraint.
class OwnConstraint[Z: C #read, Y: Z, W: Holder[Get[Y] val] ref, A: Any #any]
  is T[A, Holder[Get[C val] val] ref, W]
  fun f(): U8 iftype A <: Holder[Get[Z] val] ref => 4

class G[X: Any #any]

trait ThroughMethodParams[Z: C #read, Y: Z]
  fun f[A: Any ref, V: G[Get[Y] val] ref, W: G[Get[Z] val] ref](): U8 => 0
  fun f[A: Any ref, V: G[Get[Y] val] ref, W: G[Get[Z] val] ref](): U8
    iftype A <: G[Get[C val] val] ref => 1
  fun f[A: Any ref, V: G[Get[Y] val] ref, W: G[Get[Z] val] ref](): U8
    iftype A <: V => 2

// V and W are the same type, so this f takes the place of the one for V.
class OwnThroughMethodParams[Z: C #read, Y: Z] is ThroughMethodParams[Z, Y]
  fun f[A: Any ref, V: G[Get[Y] val] ref, W: G[Get[Z] val] ref](): U8
    iftype A <: W => 3

interface Put[X: Any #any]
  fun box put(x: X): None

// The inherited f for W can't run, because W's constraint is Put[Y] val, and
// Y's type argument is Z's.
class OwnBeforeUnreachedConstraint[Z: C #read, Y: Z, W: Put[Y] val,
  A: Any #any]
  is T[A, Put[Z] val, W]
  fun f(): U8 iftype A <: W => 4

trait MethodTypeParam[A, P: C #read, Q: C #read]
  fun f[X: Q](): U8 => 3
  fun f[X: Q](): U8 iftype A <: Get[P] val => 1
  fun f[X: Q](): U8 iftype A <: Get[Q] val => 2

// X's type argument has to be Z's, in the class's own f and the inherited ones.
class OwnMethodTypeParam[Z: C #read, A: Any #any]
  is MethodTypeParam[A, C val, Z!]
  fun f[X: Z](): U8 iftype A <: Get[X] val => 4

// Y can be C tag when Z is C iso, so A <: Z doesn't cover A <: Y.
class AliasedConstraint[Z: C #any, Y: Z!, A: C tag] is T[A, Z, Y]

trait TwoClauses[A, P, Q, R]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: P => 1
  fun f(): U8 iftype A <: R and R <: Q => 2

// Both guards that name Y match only when A, Y and Z have the same type
// argument.
class OwnTwoClauses[Z: C #read, Y: C #read, A: C #read]
  is TwoClauses[A, C val, Z, Y]
  fun f(): U8 iftype A <: Z and Y <: Z => 4

// The trait's last guard is A <: C val and C val <: Z here. It matches only
// when A and Z have the type argument C val, as the class's own guard does.
class OwnConcreteLeft[Z: C #read, A: C #read, B: C #read]
  is TwoClauses[A, B, Z, C val]
  fun f(): U8 iftype A <: Z and A <: C val => 4

trait Shape

class Square is Shape

// As in OwnConcreteLeft, but A's constraint is W, whose type argument can be a
// trait.
class OwnConcreteLeftWithTrait[Z: Square #read, W: Shape #read, A: W,
  B: Square #read]
  is TwoClauses[A, B, Z, Square val]
  fun f(): U8 iftype A <: Z and A <: Square val => 4

trait FourClauses[A, B, P, Q, R, S]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: P => 1
  fun f(): U8 iftype A <: R and R <: Q and B <: A and B <: S => 2

// The trait's last guard matches the class's own one. B <: W holds because
// B <: A holds and A's constraint is W. A <: Z gives A and Z the same type
// argument, so Z's has to be in constraint W too. The compiler still has to
// find that Square val <: Z holds.
class OwnConcreteLeftAndTrait[Z: Square #read, W: Shape #read, A: W,
  B: Any #read, P: Shape #read] is FourClauses[A, B, P, Z, Square val, W]
  fun f(): U8 iftype A <: Z and A <: Square val and B <: A => 4

trait FourClausesReordered[A, B, P, Q, R, S]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: P => 1
  fun f(): U8 iftype B <: S and A <: R and R <: Q and B <: A => 2

// The same as OwnConcreteLeftAndTrait, with B <: W before Square val <: Z.
class OwnTraitAndConcreteLeft[Z: Square #read, W: Shape #read, A: W,
  B: Any #read, P: Shape #read]
  is FourClausesReordered[A, B, P, Z, Square val, W]
  fun f(): U8 iftype A <: Z and A <: Square val and B <: A => 4

trait SecondIsRelated[A, B, P, Q, R]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: P => 1
  fun f(): U8 iftype A <: Q and B <: R => 2

// B's constraint has a class, so B <: G[(Z | None)] ref holds only when Y and Z
// have the same type argument. The trait's last guard then matches the class's
// own one.
class OwnRelatedInTypeArgument[Z: C #read, Y: C #read, A: C #read,
  B: G[(Y | None)] ref]
  is SecondIsRelated[A, B, C val, Z, G[(Z | None)] ref]
  fun f(): U8 iftype A <: Y and B <: G[(Z | None)] ref => 4

trait BoundOnAClass[A, B, D, P, Q, R]
  fun f(): U8 => 3
  fun f(): U8 iftype A <: None => 1
  fun f(): U8 iftype Q <: R and Q <: P and A <: (Q | None) and
    A <: (R | None) and B <: Q and D <: (P | None) => 2

// The trait's last guard matches the class's own one. A <: (Y | None) holds
// because Z <: Y does, and B <: Z holds because Z's type argument is a
// Square val.
class OwnBoundOnAClass[Y: Shape #read, Z: Square #read, A: Any #any,
  B: Square #read, D: Any #any]
  is BoundOnAClass[A, B, D, Square val, Z, Y]
  fun f(): U8 iftype Z <: Y and Z <: Square val and A <: (Z | None) and
    B <: Square val and D <: (Z | None) => 4

trait RelatedByClauses[A, E, D, P, Q]
  fun f(): U8 => 3
  fun f(): U8 iftype D <: None => 1
  fun f(): U8 iftype A <: Q and E <: A and E <: P => 2

// Y <: Z holds whenever the other clauses do. E's type argument is a C val, and
// E <: A and A <: (Z | None) then need Z's type argument to be one too.
class OwnRelatedByClauses[Z: C #read, Y: C val, A: Any #any, E: Any #any,
  D: Any #any]
  is RelatedByClauses[A, E, D, C val, (Z | None)]
  fun f(): U8 iftype A <: (Z | None) and E <: A and E <: C val and Y <: Z => 4

class NoG
interface HasG
  fun box g(): Any val
interface GivesG[X: Any val]
  fun box g(): X

interface GuardedByGivesG
  fun box m[M1: Any val, G1: Any val](): (U8 | String)
  fun box m[M1: Any val, G1: Any val](): U8 iftype M1 <: GivesG[G1] val

interface GuardedByHasG
  fun box m[M1: Any val, G1: Any val](): (U8 | String)
  fun box m[M1: Any val, G1: Any val](): U8 iftype M1 <: HasG val

// A Step is a GuardedByHasG, and that is a GuardedByGivesG. But the compiler
// doesn't find that a Step is a GuardedByGivesG, because it can't show that a
// NoG val isn't a GivesG[G1] val.
class Step
  fun box m[M1: Any val, G1: Any val](): (U8 | String) => 0
  fun box m[M1: Any val, G1: Any val](): (U8 | String) iftype M1 <: NoG val =>
    ""
  fun box m[M1: Any val, G1: Any val](): U8 iftype M1 <: HasG val => 1

trait BoundByAnInterface[A, B, D, P, Q, R]
  fun f(): U8 => 3
  fun f(): U8 iftype D <: None => 1
  fun f(): U8 iftype A <: P and B <: Q and B <: R => 2

// In the three classes below, B can be a Step val if Y is one too and Z is a
// GuardedByHasG val. So the capability val counts for Y, and there the guards
// differ.
class OwnBoundByAClause[Y: Step #share, Z: (GuardedByGivesG val | Step tag),
  B: Any #any, A: Any #any, D: Any #any]
  is BoundByAnInterface[A, B, D, Step tag, (Y | None), Z]
  fun f(): U8 iftype A <: Y and B <: (Y | None) and B <: Z => 4

trait BoundByAConstraint[A, D, P]
  fun f(): U8 => 3
  fun f(): U8 iftype D <: None => 1
  fun f(): U8 iftype A <: P => 2

class OwnBoundByAConstraint[Y: Step #share, Z: (GuardedByGivesG val | Step tag),
  B: ((Y | None) & Z), A: Any #any, D: Any #any]
  is BoundByAConstraint[A, D, Step tag]
  fun f(): U8 iftype A <: Y => 4

class OwnBoundByATypeParam[Y: Step #share, Z: (GuardedByGivesG val | Step tag),
  B: Z, A: Any #any, D: Any #any]
  is BoundByAnInterface[A, B, D, Step tag, (Y | None), (Y | None)]
  fun f(): U8 iftype A <: Y and B <: (Y | None) => 4

interface StepLike
  fun box m[M1: Any val, G1: Any val](): (U8 | String)
  fun box m[M1: Any val, G1: Any val](): (U8 | String) iftype M1 <: NoG val
  fun box m[M1: Any val, G1: Any val](): U8 iftype M1 <: HasG val

interface GuardedByBoth
  fun box m[M1: Any val, G1: Any val](): (U8 | String)
  fun box m[M1: Any val, G1: Any val](): U8 iftype M1 <: GivesG[G1] val
  fun box m[M1: Any val, G1: Any val](): U8 iftype M1 <: HasG val

interface Getter[X: Any val]
  fun box get(): (X | None)

trait ProvidedBox[X: Any val]

class StepBox[X: Any val] is ProvidedBox[X]
  fun box get(): (X | None) => None

// A StepBox[GuardedByHasG val] val is in Y's constraint, because GuardedByHasG
// is equivalent to StepLike. It is also in each R that Main uses, because
// GuardedByHasG is a GuardedByGivesG and is equivalent to GuardedByBoth. The
// compiler doesn't find that StepLike is either of those.
class OwnBoundByATypeArgument[R: Any #any, Y: StepBox[StepLike val] #share,
  B: Any #any, A: Any #any, D: Any #any]
  is BoundByAnInterface[A, B, D, StepBox[StepLike val] tag, (Y | None), R]
  fun f(): U8 iftype A <: Y and B <: (Y | None) and B <: R => 4

// B can be a Step val when A is a GuardedByHasG val, although the compiler
// doesn't find that a Step is a GuardedByGivesG.
class BoundThroughATypeParam[A: GuardedByGivesG val, B: A] is OneForAStep[B]

trait OneForAStep[A]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: Step val => 1

class BoundInItsUser[A: GuardedByGivesG val] is OneForAStep[A]

// E is in BoundInItsUser's constraint, although the compiler doesn't find that
// a Step is.
class UsesBound[E: GuardedByHasG val]
  fun f(): U8 => BoundInItsUser[E].f()

trait OneForAGetter[A]
  fun f(): U8 => 0
  fun f(): U8 iftype A <: Getter[GuardedByGivesG val] val => 1

// A can be a StepBox[GuardedByHasG val] val, and that is a
// Getter[GuardedByGivesG val] val. The compiler doesn't find that a
// StepBox[StepLike val] val is a Getter[GuardedByGivesG val] val.
class BoundByAGenericClass[A: StepBox[StepLike val] val] is OneForAGetter[A]

trait RelatedOnTheRight[A, D, P, Q]
  fun f(): U8 => 3
  fun f(): U8 iftype D <: None => 1
  fun f(): U8 iftype A <: Q and P <: A => 2

// Y <: Z holds whenever the other clauses do. Y <: A and A <: (Z | None) need
// Z's type argument to be a C val.
class OwnRelatedOnTheRight[Z: C #read, Y: C val, A: Any #any, D: Any #any]
  is RelatedOnTheRight[A, D, Y, (Z | None)]
  fun f(): U8 iftype A <: (Z | None) and Y <: A and Y <: Z => 4

trait RelatedByAConstraint[A, B, D, P, Q]
  fun f(): U8 => 3
  fun f(): U8 iftype D <: None => 1
  fun f(): U8 iftype A <: P and B <: Q => 2

// B <: G[Z] ref needs A and Z to have the same type argument.
class OwnRelatedByAConstraint[Z: C #read, Y: C val, A: Any #any, B: G[A] ref,
  D: Any #any]
  is RelatedByAConstraint[A, B, D, C val, G[Z] ref]
  fun f(): U8 iftype A <: C val and B <: G[Z] ref and Y <: Z => 4

// Y1 and Y2 have the same type argument.
class OwnAliasedSiblings[Z: C #any, Y1: Z!, Y2: Z!, A: C #any]
  is T[A, C val, Y1]
  fun f(): U8 iftype A <: Y2 => 4

class TwoTraitsCovC
interface TwoTraitsCovEmpty

trait TwoTraitsCovL[
  P: TwoTraitsCovC #read,
  Q: TwoTraitsCovC #read,
  A: Any #any]
  fun box f(): (U8 | String)
  fun box f(): U8 iftype A <: P
  fun box f(): String iftype A <: Q
  fun box f(): U8 iftype A <: TwoTraitsCovEmpty box

trait TwoTraitsCovR[
  P: TwoTraitsCovC #read,
  Q: TwoTraitsCovC #read,
  A: Any #any]
  fun box f(): (U8 | String)
  fun box f(): U8 iftype A <: P
  fun box f(): U8 iftype A <: TwoTraitsCovEmpty box
  fun box f(): String iftype A <: Q

trait TwoTraitsCovB[
  P: TwoTraitsCovC #read,
  Q: TwoTraitsCovC #read,
  A: Any #any]
  fun box f(): (U8 | String)
  fun box f(): U8 iftype A <: P
  fun box f(): String iftype A <: (Q & Any #any)
  fun box f(): U8 iftype A <: TwoTraitsCovEmpty box

interface TwoTraitsCovI[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  fun box f(): (U8 | String)
  fun box f(): U8 iftype A <: Y
  fun box f(): U8 iftype A <: TwoTraitsCovEmpty box

trait TwoTraitsCovT1[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  is (TwoTraitsCovL[Y, Z, A] & TwoTraitsCovR[Y, Z, A])

trait TwoTraitsCovT2[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  is (TwoTraitsCovR[Y, Z, A] & TwoTraitsCovL[Y, Z, A])

trait TwoTraitsCovB1[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  is (TwoTraitsCovL[Y, Z, A] & TwoTraitsCovB[Y, Z, A])

trait TwoTraitsCovB2[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  is (TwoTraitsCovB[Y, Z, A] & TwoTraitsCovL[Y, Z, A])

class TwoTraitsCovLR[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  is TwoTraitsCovT1[Z, Y, A]
  fun box f(): (U8 | String) => 3
  fun box f(): U8 iftype A <: Y => 1
  fun box f(): U8 iftype A <: TwoTraitsCovEmpty box => 2

class TwoTraitsCovRL[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  is TwoTraitsCovT2[Z, Y, A]
  fun box f(): (U8 | String) => 3
  fun box f(): U8 iftype A <: Y => 1
  fun box f(): U8 iftype A <: TwoTraitsCovEmpty box => 2

class TwoTraitsCovBLR[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  is TwoTraitsCovB1[Z, Y, A]
  fun box f(): (U8 | String) => 3
  fun box f(): U8 iftype A <: Y => 1
  fun box f(): U8 iftype A <: TwoTraitsCovEmpty box => 2

class TwoTraitsCovBRL[Z: TwoTraitsCovC #read, Y: Z, A: Any #any]
  is TwoTraitsCovB2[Z, Y, A]
  fun box f(): (U8 | String) => 3
  fun box f(): U8 iftype A <: Y => 1
  fun box f(): U8 iftype A <: TwoTraitsCovEmpty box => 2

actor Main
  new create(env: Env) =>
    let results = [
      as (String, U8, U8):
      ("read ref val", Read[C ref, C val].f(), 2)
      ("read val val", Read[C val, C val].f(), 1)
      ("read ref box", Read[C ref, C box].f(), 3)
      ("alias iso tag", Alias[C iso, C tag].f(), 2)
      ("alias tag tag", Alias[C tag, C tag].f(), 1)
      ("unrelated ref val val", Unrelated[C ref, C val, C val].f(), 2)
      ("unrelated val val val", Unrelated[C val, C val, C val].f(), 1)
      ("own unrelated ref val ref", OwnUnrelated[C ref, C val, C ref].f(), 2)
      ("own unrelated ref val val", OwnUnrelated[C ref, C val, C val].f(), 4)
      ("own bounded val", OwnBounded[C val, C val, C val].f(), 1)
      ("own bounded ref", OwnBounded[C ref, C ref, C ref].f(), 4)
      ("own bound val", OwnBound[C val, C val, C val].f(), 1)
      ("own bound ref", OwnBound[C ref, C ref, C ref].f(), 4)
      ( "own shared bound val",
        OwnSharedBound[C val, C val, C val, C val].f(), 1)
      ( "own shared bound ref",
        OwnSharedBound[C ref, C ref, C ref, C ref].f(), 4)
      ( "own bounded twice val",
        OwnBoundedTwice[C val, C val, C val, C val].f(), 1)
      ( "own bounded twice ref",
        OwnBoundedTwice[C ref, C ref, C ref, C ref].f(), 4)
      ("own alias bounded val", OwnAliasBounded[C val, C val, C val].f(), 1)
      ("own alias bounded ref", OwnAliasBounded[C ref, C ref, C ref].f(), 4)
      ( "own intersection bounded val",
        OwnIntersectionBounded[C val, C val, C val].f(), 1)
      ( "own intersection bounded ref",
        OwnIntersectionBounded[C ref, C ref, C ref].f(), 4)
      ("own aliased bound val", OwnAliasedBound[C val, C val, C val].f(), 1)
      ("own aliased bound ref", OwnAliasedBound[C ref, C ref, C ref].f(), 4)
      ( "own bound together val",
        OwnBoundTogether[C val, C val, C val, C val].f(), 1)
      ( "own bound together ref",
        OwnBoundTogether[C ref, C ref, C ref, C ref].f(), 4)
      ("own replaces first val", OwnReplacesFirst[C val, C val, C val].f(), 4)
      ( "own replaces first val box",
        OwnReplacesFirst[C val, C val, C box].f(), 3)
      ("own before shared val", OwnBeforeShared[C val, C val, C val].f(), 4)
      ("own before shared ref", OwnBeforeShared[C ref, C ref, C ref].f(), 1)
      ( "own before siblings val",
        OwnBeforeSiblings[C val, C val, C val, C val].f(), 4)
      ( "own before siblings ref",
        OwnBeforeSiblings[C ref, C ref, C ref, C ref].f(), 1)
      ( "own before unreached ref",
        OwnBeforeUnreached[C ref, C ref, C ref].f(), 4)
      ( "own before unreached none",
        OwnBeforeUnreached[C ref, C ref, None].f(), 1)
      ( "own before covered together ref",
        OwnBeforeCoveredTogether[C ref, C ref, C ref].f(), 4)
      ( "own before covered together none",
        OwnBeforeCoveredTogether[C ref, C ref, None].f(), 5)
      ("unreached ref", Unreached[C ref, C ref, C ref].f(), 1)
      ("unreached val", Unreached[C ref, C ref, C val].f(), 3)
      ( "own before unreached abstract",
        OwnBeforeUnreachedAbstract[C ref, C ref, C ref].f(), 4)
      ("unreached always", UnreachedAlways[C ref, C ref].f(), 1)
      ( "unreached and another",
        UnreachedAndAnother[C ref, C ref, C ref].f(), 1)
      ( "unreached abstract and another",
        UnreachedAbstractAndAnother[C ref, C ref, C ref].f(), 1)
      ( "another and unreached",
        AnotherAndUnreached[C ref, C ref, C ref].f(), 1)
      ( "own unreached and another",
        OwnUnreachedAndAnother[C ref, C ref, C ref].f(), 4)
      ( "own another and unreached",
        OwnAnotherAndUnreached[C ref, C ref, C ref].f(), 4)
      ( "abstract and unreached",
        AbstractAndUnreached[C ref, C ref, C ref].f(), 1)
      ( "unreached and abstract",
        UnreachedAndAbstract[C ref, C ref, C ref].f(), 1)
      ("always default", AlwaysDefault[C ref, C ref].f(), 1)
      ( "always default under bound",
        AlwaysDefaultUnderBound[C ref, C ref, C ref].f(), 1)
      ("own two sets ref", OwnTwoSets[C ref, C ref, C ref].f(), 4)
      ("own two sets val", OwnTwoSets[C ref, C ref, C val].f(), 3)
      ("unreached partial ref", UnreachedPartial[C ref, C ref, C ref](), 1)
      ("unreached partial val", UnreachedPartial[C ref, C ref, C val](), 3)
      ( "unreached through middle",
        UnreachedThroughMiddle[C ref, C ref, C ref].f(), 1)
      ( "own through method params val",
        OwnThroughMethodParams[C val, C val].f[G[Get[C val] val] ref,
          G[Get[C val] val] ref, G[Get[C val] val] ref](), 1)
      ( "own through method params ref",
        OwnThroughMethodParams[C ref, C ref].f[G[Get[C ref] val] ref,
          G[Get[C ref] val] ref, G[Get[C ref] val] ref](), 3)
      ( "own before narrower ref",
        OwnBeforeNarrower[C ref, C ref, C ref].f(), 4)
      ( "own before narrower val",
        OwnBeforeNarrower[C ref, C ref, C val].f(), 3)
      ("own from two traits", OwnFromTwoTraits[C ref, C ref, C ref].f(), 4)
      ( "own from two traits default",
        OwnFromTwoTraits[C ref, C ref, C val].f(), 3)
      ( "own viewpoint val",
        OwnViewpoint[C val, C val, C val, Get[Get[C val] val] val].f(), 1)
      ( "own viewpoint ref",
        OwnViewpoint[C ref, C ref, C val, Get[Get[C ref] val] val].f(), 4)
      ( "own constraint",
        OwnConstraint[C val, C val, Holder[Get[C val] val] ref,
          Holder[Get[C val] val] ref].f(), 1)
      ( "own before unreached constraint",
        OwnBeforeUnreachedConstraint[C val, C val, Put[C val] val,
          Put[C val] val].f(), 4)
      ( "own method type parameter val",
        OwnMethodTypeParam[C val, Get[C val] val].f[C val](), 1)
      ( "own method type parameter ref",
        OwnMethodTypeParam[C ref, Get[C ref] val].f[C ref](), 4)
      ("aliased constraint", AliasedConstraint[C iso, C tag, C tag].f(), 2)
      ("own two clauses val", OwnTwoClauses[C val, C val, C val].f(), 1)
      ("own two clauses ref", OwnTwoClauses[C ref, C ref, C ref].f(), 4)
      ("own concrete left val", OwnConcreteLeft[C val, C val, C val].f(), 1)
      ("own concrete left ref", OwnConcreteLeft[C val, C val, C ref].f(), 4)
      ("own concrete left none", OwnConcreteLeft[C ref, C val, C ref].f(), 3)
      ( "own concrete left with a trait val",
        OwnConcreteLeftWithTrait[Square val, Shape val, Square val,
          Square val].f(), 1)
      ( "own concrete left with a trait ref",
        OwnConcreteLeftWithTrait[Square val, Shape val, Square val,
          Square ref].f(), 4)
      ( "own concrete left and trait val",
        OwnConcreteLeftAndTrait[Square val, Shape val, Square val, Square val,
          Shape val].f(), 1)
      ( "own concrete left and trait ref",
        OwnConcreteLeftAndTrait[Square val, Shape val, Square val, Square val,
          Shape ref].f(), 4)
      ( "own trait and concrete left val",
        OwnTraitAndConcreteLeft[Square val, Shape val, Square val, Square val,
          Shape val].f(), 1)
      ( "own trait and concrete left ref",
        OwnTraitAndConcreteLeft[Square val, Shape val, Square val, Square val,
          Shape ref].f(), 4)
      ( "own related in a type argument val",
        OwnRelatedInTypeArgument[C val, C val, C val,
          G[(C val | None)] ref].f(), 1)
      ( "own related in a type argument box",
        OwnRelatedInTypeArgument[C box, C box, C box,
          G[(C box | None)] ref].f(), 4)
      ( "own bound on a class none",
        OwnBoundOnAClass[Square val, Square val, None, Square val,
          Square val].f(), 1)
      ( "own bound on a class val",
        OwnBoundOnAClass[Square val, Square val, Square val, Square val,
          Square val].f(), 4)
      ( "own related by clauses none",
        OwnRelatedByClauses[C val, C val, C val, C val, None].f(), 1)
      ( "own related by clauses val",
        OwnRelatedByClauses[C val, C val, C val, C val, C val].f(), 4)
      ( "own bound by a clause",
        OwnBoundByAClause[Step val, GuardedByHasG val, Step val, Step val,
          None].f(), 4)
      ( "own bound by a constraint",
        OwnBoundByAConstraint[Step val, GuardedByHasG val, Step val, Step val,
          None].f(), 4)
      ( "own bound by an interface's type argument",
        OwnBoundByATypeArgument[
          (Getter[GuardedByGivesG val] val
            | StepBox[StepLike val] tag),
          StepBox[StepLike val] val, StepBox[GuardedByHasG val] val,
          StepBox[StepLike val] val, None].f(), 4)
      ( "own bound by a trait's type argument",
        OwnBoundByATypeArgument[
          (ProvidedBox[GuardedByBoth val] val
            | StepBox[StepLike val] tag),
          StepBox[StepLike val] val, StepBox[GuardedByHasG val] val,
          StepBox[StepLike val] val, None].f(), 4)
      ( "own bound by a class's type argument",
        OwnBoundByATypeArgument[
          (StepBox[GuardedByBoth val] val
            | StepBox[StepLike val] tag),
          StepBox[StepLike val] val, StepBox[GuardedByHasG val] val,
          StepBox[StepLike val] val, None].f(), 4)
      ( "bound through a type parameter",
        BoundThroughATypeParam[GuardedByHasG val, Step val].f(), 1)
      ( "bound in its user", UsesBound[Step val].f(), 1)
      ( "bound by a generic class",
        BoundByAGenericClass[StepBox[GuardedByHasG val] val].f(), 1)
      ( "own bound by a type parameter",
        OwnBoundByATypeParam[Step val, GuardedByHasG val, Step val, Step val,
          None].f(), 4)
      ( "own related on the right none",
        OwnRelatedOnTheRight[C val, C val, C val, None].f(), 1)
      ( "own related on the right val",
        OwnRelatedOnTheRight[C val, C val, C val, C val].f(), 4)
      ( "own related by a constraint none",
        OwnRelatedByAConstraint[C val, C val, C val, G[C val] ref,
          None].f(), 1)
      ( "own related by a constraint val",
        OwnRelatedByAConstraint[C val, C val, C val, G[C val] ref,
          C val].f(), 4)
      ( "own aliased siblings val",
        OwnAliasedSiblings[C val, C val, C val, C val].f(), 1)
      ( "own aliased siblings tag",
        OwnAliasedSiblings[C iso, C tag, C tag, C tag].f(), 4)
      ("read through the trait", through_t[C ref, C val](Read[C ref, C val]), 2)
      ( "own bounded through the trait",
        through_t[C val, C val](OwnBounded[C val, C val, C val]), 1)
      ( "two traits covered LR hit",
        through_two_traits_t1[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC val](
          TwoTraitsCovLR[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC val]), 1)
      ( "two traits covered RL hit",
        through_two_traits_t2[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC val](
          TwoTraitsCovRL[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC val]), 1)
      ( "two traits covered LR empty",
        through_two_traits_t1[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC box](
          TwoTraitsCovLR[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC box]), 2)
      ( "two traits covered RL empty",
        through_two_traits_t2[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC box](
          TwoTraitsCovRL[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC box]), 2)
      ( "two traits covered LR default",
        through_two_traits_t1[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC ref](
          TwoTraitsCovLR[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC ref]), 3)
      ( "two traits covered RL default",
        through_two_traits_t2[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC ref](
          TwoTraitsCovRL[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC ref]), 3)
      ( "two traits distinct covered LR hit",
        through_two_traits_b1[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC val](
          TwoTraitsCovBLR[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC val]), 1)
      ( "two traits distinct covered RL hit",
        through_two_traits_b2[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC val](
          TwoTraitsCovBRL[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC val]), 1)
      ( "two traits distinct covered LR empty",
        through_two_traits_b1[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC box](
          TwoTraitsCovBLR[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC box]), 2)
      ( "two traits distinct covered RL empty",
        through_two_traits_b2[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC box](
          TwoTraitsCovBRL[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC box]), 2)
      ( "two traits distinct covered LR default",
        through_two_traits_b1[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC ref](
          TwoTraitsCovBLR[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC ref]), 3)
      ( "two traits distinct covered RL default",
        through_two_traits_b2[TwoTraitsCovC val, TwoTraitsCovC val,
          TwoTraitsCovC ref](
          TwoTraitsCovBRL[TwoTraitsCovC val, TwoTraitsCovC val,
            TwoTraitsCovC ref]), 3)
    ]

    for (name, got, expected) in results.values() do
      if got != expected then
        env.err.print(name + ": got " + got.string() + ", expected " +
          expected.string())
        @pony_exitcode(1)
      end
    end

  fun through_t[P, Q](t: T[C val, P, Q] box): U8 =>
    t.f()

  fun through_two_traits_t1[Z: TwoTraitsCovC #read, Y: Z, A: Any #any](
    t: TwoTraitsCovT1[Z, Y, A] box)
    : U8
  =>
    through_two_traits_cov[Z, Y, A](t)

  fun through_two_traits_t2[Z: TwoTraitsCovC #read, Y: Z, A: Any #any](
    t: TwoTraitsCovT2[Z, Y, A] box)
    : U8
  =>
    through_two_traits_cov[Z, Y, A](t)

  fun through_two_traits_b1[Z: TwoTraitsCovC #read, Y: Z, A: Any #any](
    t: TwoTraitsCovB1[Z, Y, A] box)
    : U8
  =>
    through_two_traits_cov[Z, Y, A](t)

  fun through_two_traits_b2[Z: TwoTraitsCovC #read, Y: Z, A: Any #any](
    t: TwoTraitsCovB2[Z, Y, A] box)
    : U8
  =>
    through_two_traits_cov[Z, Y, A](t)

  fun through_two_traits_cov[Z: TwoTraitsCovC #read, Y: Z, A: Any #any](
    i: TwoTraitsCovI[Z, Y, A] box)
    : U8
  =>
    match i.f()
    | let u: U8 => u
    | let _: String => 99
    end
