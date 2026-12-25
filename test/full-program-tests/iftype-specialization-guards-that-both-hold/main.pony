use @pony_exitcode[None](code: I32)

// ComparesU8, ScalesF64 and ByCapability are subtypes of their interfaces. The
// other primitives before Is aren't. Apart from SharesEach, each returns the
// wrong type for some type arguments that satisfy the guard of the interface's
// second method, and ponyc has to find such type arguments.

// The constraint of A names A itself.
interface val Compares
  fun f[A: Comparable[A] val](a: A): Stringable
  fun f[A: Comparable[A] val](a: A): U8 iftype A <: U8

primitive ComparesU8
  fun f[A: Comparable[A] val](a: A): Stringable => "g"
  fun f[A: Comparable[A] val](a: A): U8 iftype A <: U8 => 5

primitive ComparesNone
  fun f[A: Comparable[A] val](a: A): Stringable => "c"

primitive ComparesString
  fun f[A: Comparable[A] val](a: A): Stringable => "c"
  fun f[A: Comparable[A] val](a: A): String iftype A <: U8 => "s"

interface val Scales
  fun f[A: (Real[A] val & Number)](a: A): (A | None)
  fun f[A: (Real[A] val & Number)](a: A): A iftype A <: F64

primitive ScalesF64
  fun f[A: (Real[A] val & Number)](a: A): (A | None) => None
  fun f[A: (Real[A] val & Number)](a: A): A iftype A <: F64 => a + a

primitive ScalesNone
  fun f[A: (Real[A] val & Number)](a: A): (A | None) => None

interface val ScalesFloat
  fun f[A: (Real[A] val & Number)](a: A): (A | None)
  fun f[A: (Real[A] val & Number)](a: A): A iftype A <: Float

// G is the type argument in the guard on M.
interface val Fills
  fun f[M: Any val, G: Any val](g: G): (U8 | String)
  fun f[M: Any val, G: Any val](g: G): U8 iftype M <: Array[G] val

primitive FillsNone
  fun f[M: Any val, G: Any val](g: G): (U8 | String) => "c"

// The type argument for X names Y, and the one for Y names Z.
interface val Nests
  fun f[X: Any val, Y: Any val, Z: Any val](): (U8 | String)
  fun f[X: Any val, Y: Any val, Z: Any val](): U8
    iftype X <: Array[Y] val and Y <: Array[Z] val and Z <: U8

primitive NestsNone
  fun f[X: Any val, Y: Any val, Z: Any val](): (U8 | String) => "s"

// No guard names A or K.
interface HasOwnHash[K]
  fun own_hash(): USize
  fun same(that: box->K!): Bool

interface val Others
  fun f[A, K: HasOwnHash[K] val, M: Any val](): (U8 | String)
  fun f[A, K: HasOwnHash[K] val, M: Any val](): U8 iftype M <: U8

primitive OthersNone
  fun f[A, K: HasOwnHash[K] val, M: Any val](): (U8 | String) => "s"

// No class here has both name and size, so only an intersection satisfies the
// guards of Names and SizeFirst.
interface val Named
  fun name(): String

interface val Sized
  fun size(): USize

interface val Names
  fun f[A: Any val](a: A): (String | USize)
  fun f[A: Any val](a: A): String iftype A <: Named

primitive SizeFirst
  fun f[A: Any val](a: A): (String | USize) => 0
  fun f[A: Any val](a: A): USize iftype A <: Sized => a.size()
  fun f[A: Any val](a: A): String iftype A <: Named => a.name()

// Only the U16 of the two unions satisfies both guards.
interface val SmallText
  fun f[A: Any val](a: A): (String | U8)
  fun f[A: Any val](a: A): String iftype A <: (U8 | U16)

primitive LargeNumber
  fun f[A: Any val](a: A): (String | U8) => 0
  fun f[A: Any val](a: A): U8 iftype A <: (U16 | U32) => 1
  fun f[A: Any val](a: A): String iftype A <: (U8 | U16) => "s"

// The result is the type parameter, so only a type smaller than Named shows
// that a Named doesn't fit.
interface val Keeps
  fun f[A: Named, M: Any val](a: A): Any val
  fun f[A: Named, M: Any val](a: A): A iftype M <: U8

primitive KeepsNamed
  fun f[A: Named, M: Any val](a: A): Named => a

// The constraint of M comes from the type argument for X.
interface val Bounded[X: Comparable[X] val]
  fun f[M: X, N: Any val](): (U8 | String)
  fun f[M: X, N: Any val](): U8 iftype N <: U8

primitive BoundedNone
  fun f[M: U8, N: Any val](): (U8 | String) => "s"

// T is only named by the constraint of S. The type argument for T is in the one
// for S.
interface val Sizes
  fun f[T: Any val, S: Seq[T] ref](s: S): (USize | None)
  fun f[T: Any val, S: Seq[T] ref](s: S): USize iftype S <: Array[U16]

primitive SizesNone
  fun f[T: Any val, S: Seq[T] ref](s: S): (USize | None) => None

// No guard names D, and only a class with a constructor fits it.
interface val HasDefault
  new val create()
  fun name(): String

interface val UsesDefault
  fun f[A: Any val, D: HasDefault](): (U8 | String)
  fun f[A: Any val, D: HasDefault](): U8 iftype A <: U8

primitive UsesDefaultNone
  fun f[A: Any val, D: HasDefault](): (U8 | String) => D.name()

// SharesEach always returns a U8, because each A satisfies one of its first two
// guards. But neither guard holds for every A, and ponyc doesn't combine them,
// so SharesEach isn't a Shares (see Guard coverage in
// design/PONY_LANGUAGE_DESIGN.md).
interface val Shares
  fun f[A: Any #share, B: Any val](): (U8 | String)
  fun f[A: Any #share, B: Any val](): U8 iftype B <: U8

primitive SharesEach
  fun f[A: Any #share, B: Any val](): U8 iftype A <: Any val => 1
  fun f[A: Any #share, B: Any val](): U8 iftype A <: Any tag => 2
  fun f[A: Any #share, B: Any val](): (U8 | String) => "s"

// A Shown is a Stringable already, so an intersection with that isn't smaller.
interface Shown is Stringable
  fun shown(): Bool

interface val KeepsShown
  fun f[A: Shown ref, M: Any val](a: A): Any
  fun f[A: Shown ref, M: Any val](a: A): A iftype M <: U8

primitive KeepsShownRef
  fun f[A: Shown ref, M: Any val](a: A): Shown ref => a

// Only one member of the constraint shows that the union isn't an A.
class val Left
class val Right

interface val KeepsMember
  fun f[A: (Left | Right), M: Any val](a: A): (Left | Right | None)
  fun f[A: (Left | Right), M: Any val](a: A): A iftype M <: U8

primitive KeepsUnion
  fun f[A: (Left | Right), M: Any val](a: A): (Left | Right) => a

// No guard names A, and the result is an A.
interface val Floats
  fun f[A: FloatingPoint[A] val, M: Any val](a: A): (A | None)
  fun f[A: FloatingPoint[A] val, M: Any val](a: A): A iftype M <: U8

primitive FloatsNone
  fun f[A: FloatingPoint[A] val, M: Any val](a: A): (A | None) => None

// The type argument for A needs one for B, and every type fits B.
class Holds[X]

interface val HoldsAny
  fun f[A, B](): (U8 | String)
  fun f[A, B](): U8 iftype A <: Holds[B] ref

primitive HoldsAnyNone
  fun f[A, B](): (U8 | String) => "s"

// ReadsVal's own guard holds for each A that is a val, so only a ref or a box
// shows that ReadsVal isn't a Reads.
interface val Reads
  fun f[A: Holds[U8] #read, M: Any val](): (U8 | String)
  fun f[A: Holds[U8] #read, M: Any val](): U8 iftype M <: U8

primitive ReadsVal
  fun f[A: Holds[U8] #read, M: Any val](): (U8 | String) => "s"
  fun f[A: Holds[U8] #read, M: Any val](): U8 iftype A <: Holds[U8] val => 1

// The type argument for T is in the type argument of the one for S.
type Sixteens is Array[U16] val

interface val SizesNested
  fun f[T: Any val, S: Seq[Array[T] val] ref](s: S): (USize | None)
  fun f[T: Any val, S: Seq[Array[T] val] ref](s: S): USize
    iftype S <: Array[Sixteens]

primitive SizesNestedNone
  fun f[T: Any val, S: Seq[Array[T] val] ref](s: S): (USize | None) => None

// The same as KeepsMember, with an alias as the constraint.
type Side is (Left | Right)

interface val KeepsSide
  fun f[A: Side, M: Any val](a: A): (Left | Right | None)
  fun f[A: Side, M: Any val](a: A): A iftype M <: U8

primitive KeepsSides
  fun f[A: Side, M: Any val](a: A): (Left | Right) => a

// Only an intersection satisfies the constraint and the guard.
interface val NamesNamed
  fun f[A: Named](a: A): (String | USize)
  fun f[A: Named](a: A): String iftype A <: Sized

primitive NamesAll
  fun f[A: Named](a: A): (String | USize) => a.name()

// The type argument for M needs one for A, and only integers fit A.
interface val Integers
  fun f[A: Integer[A] val, M: Any val](): (U8 | String)
  fun f[A: Integer[A] val, M: Any val](): U8 iftype M <: Array[A] val

primitive IntegersNone
  fun f[A: Integer[A] val, M: Any val](): (U8 | String) => "s"

// A String is smaller than the constraint.
interface val KeepsSized
  fun f[A: (Stringable val & Sized val), M: Any val](a: A): Any val
  fun f[A: (Stringable val & Sized val), M: Any val](a: A): A iftype M <: U8

primitive KeepsSizedVal
  fun f[A: (Stringable val & Sized val), M: Any val](a: A)
    : (Stringable val & Sized val)
  =>
    a

// A Quiet is an InputNotify already, so an intersection with that isn't smaller.
interface Quiet is InputNotify
  fun quiet(): Bool

interface val KeepsQuiet
  fun f[A: Quiet ref, M: Any val](a: A): Any
  fun f[A: Quiet ref, M: Any val](a: A): A iftype M <: U8

primitive KeepsQuietRef
  fun f[A: Quiet ref, M: Any val](a: A): Quiet ref => a

// A guard needs the exact capability, so no type fits both guards of
// ByCapability, and the one for `val` doesn't matter for Describes.
interface val Describes
  fun f[A: Holds[U8] #share](): (String | None)
  fun f[A: Holds[U8] #share](): None iftype A <: Holds[U8] tag

primitive ByCapability
  fun f[A: Holds[U8] #share](): (String | None) => None
  fun f[A: Holds[U8] #share](): String iftype A <: Holds[U8] val => "val"
  fun f[A: Holds[U8] #share](): None iftype A <: Holds[U8] tag => None

// Only a String ref fits the constraint and the guard.
interface val ComparesRef
  fun f[A: Comparable[A] ref](): (U8 | String)
  fun f[A: Comparable[A] ref](): U8 iftype A <: Stringable ref

primitive ComparesRefNone
  fun f[A: Comparable[A] ref](): (U8 | String) => "s"

primitive Is[I: Any val]
  fun guard[A: Any val](): Bool => false
  fun guard[A: Any val](): Bool iftype A <: I => true

  fun condition[A: Any val](): Bool =>
    iftype A <: I then true else false end

  fun value(a: Any val): Bool =>
    match a
    | let _: I => true
    else false
    end

  fun apply[A: Any val](a: A): (Bool | None) =>
    let is_i = guard[A]()
    if (condition[A]() == is_i) and (value(a) == is_i) then is_i end

actor Main
  new create(env: Env) =>
    let compares: Compares = ComparesU8
    let scales: Scales = ScalesF64

    let checks = [ as (Bool | None):
      compares.f[U8](3).string() == "5"
      compares.f[U16](3).string() == "g"
      match scales.f[F64](2) | let r: F64 => r == 4 else false end
    ]
    let subtypes = [ as (Bool | None):
      Is[Compares](ComparesU8)
      Is[Scales](ScalesF64)
      Is[Describes](ByCapability)
    ]
    let others = [ as (Bool | None):
      Is[Compares](ComparesNone)
      Is[Compares](ComparesString)
      Is[Scales](ScalesNone)
      Is[Fills](FillsNone)
      Is[ScalesFloat](ScalesNone)
      Is[Nests](NestsNone)
      Is[Others](OthersNone)
      Is[Names](SizeFirst)
      Is[SmallText](LargeNumber)
      Is[Keeps](KeepsNamed)
      Is[Bounded[U8]](BoundedNone)
      Is[Sizes](SizesNone)
      Is[UsesDefault](UsesDefaultNone)
      Is[Shares](SharesEach)
      Is[KeepsShown](KeepsShownRef)
      Is[KeepsMember](KeepsUnion)
      Is[Floats](FloatsNone)
      Is[HoldsAny](HoldsAnyNone)
      Is[Reads](ReadsVal)
      Is[SizesNested](SizesNestedNone)
      Is[KeepsSide](KeepsSides)
      Is[NamesNamed](NamesAll)
      Is[Integers](IntegersNone)
      Is[KeepsSized](KeepsSizedVal)
      Is[KeepsQuiet](KeepsQuietRef)
      Is[ComparesRef](ComparesRefNone)
    ]

    var code: I32 = 0
    for (i, c) in checks.pairs() do
      if not (match c | let b: Bool => b else false end) then
        code = 1 + i.i32()
      end
    end
    for (i, c) in subtypes.pairs() do
      if not (match c | let b: Bool => b else false end) then
        code = 11 + i.i32()
      end
    end
    for (i, c) in others.pairs() do
      if (match c | let b: Bool => b else true end) then
        code = 21 + i.i32()
      end
    end
    @pony_exitcode(code)
