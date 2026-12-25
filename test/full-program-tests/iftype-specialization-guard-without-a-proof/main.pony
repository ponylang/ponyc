use @pony_exitcode[None](code: I32)

// A Step is a Guarded, because no type is both a NoG and a GivesG. The compiler
// can't show that, and it can't show the opposite. No answer below depends on
// it.

class NoG
interface HasG
  fun box g(): Any val
interface GivesG[X: Any val]
  fun box g(): X
interface Guarded
  fun box m[M: Any val, G: Any val](): (U8 | String)
  fun box m[M: Any val, G: Any val](): U8 iftype M <: GivesG[G] val
class Step
  fun box m[M: Any val, G: Any val](): (U8 | String) => 0
  fun box m[M: Any val, G: Any val](): (U8 | String)
    iftype M <: NoG val => ""
  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val => 1

// The compiler does find that a Step is a GuardedByHasG, and that one is a
// Guarded.
interface GuardedByHasG
  fun box m[M: Any val, G: Any val](): (U8 | String)
  fun box m[M: Any val, G: Any val](): U8 iftype M <: HasG val

interface GivesU8
  fun box f[M: Step val](): U8

interface AlwaysGivesU8
  fun box f[M: Any val](): U8

// Neither method gives a U8, whether M's guard holds or not.
class StringFirst
  fun box f[M: Any val](): (U8 | String) => ""
  fun box f[M: Any val](): String iftype M <: (Guarded val | Step val) => ""

class StringLast
  fun box f[M: Any val](): (U8 | String) => ""
  fun box f[M: Any val](): String iftype M <: (Step val | Guarded val) => ""

// The first guard may shadow the second one.
class AllStrings[X: Any val]
  fun box f[M: Any val](): String => "a"
  fun box f[M: Any val](): String iftype M <: Guarded val => "b"
  fun box f[M: Any val](): String iftype M <: Step val => "c"

// The guard holds, although the compiler can't tell for its first clause.
class OrGuard[X: Any val]
  fun box f[M: Any val](): String => "a"
  fun box f[M: Any val](): String iftype X <: Guarded val or X <: Step val =>
    "b"

// No guard makes a method with a parameter match one without.
class TakesOne
  fun box f[M: Any val](x: U8): (U8 | String) => ""
  fun box f[M: Any val](x: U8): U8 iftype M <: Guarded val => 1

primitive Is[A: Any val, B: Any val]
  fun apply(): Bool => false
  fun apply(): Bool iftype A <: B => true

trait T[A, D, P]
  fun f(): U8 => 3
  fun f(): U8 iftype D <: None => 1
  fun f(): U8 iftype A <: P => 2

// Y can be a Step val, so K's guard differs from the inherited one, and K's
// method goes in front of the one for D.
class K[Y: Step #share, Z: (Guarded val | Step tag), B: ((Y | None) & Z),
  A: Any #any, D: Any #any] is T[A, D, Step tag]
  fun f(): U8 iftype A <: Y => 4

class IsGuarded
  fun box m[M: Any val, G: Any val](): U8 => 0

trait OneForBoth[A]
  fun g(): U8 => 0
  fun g(): U8 iftype A <: Step val and A <: Guarded val => 1

class Inherits[A] is OneForBoth[A]

actor Main
  new create(env: Env) =>
    let checks: Array[(String, Bool)] =
      [ ("string first", Is[StringFirst val, GivesU8 val]() == false)
        ("string last", Is[StringLast val, GivesU8 val]() == false)
        ("all strings", Is[AllStrings[U8] val, AlwaysGivesU8 val]() == false)
        ("or guard", Is[OrGuard[Step val] val, AlwaysGivesU8 val]() == false)
        ("takes one", Is[TakesOne val, GivesU8 val]() == false)
        ( "own guard in front",
          K[Step val, GuardedByHasG val, Step val, Step val, None].f() == 4)
        ("guard that no type satisfies", Inherits[U8].g() == 0)
        ("second clause fails", Inherits[IsGuarded val].g() == 0) ]

    for (name, ok) in checks.values() do
      if not ok then
        env.out.print("wrong method: " + name)
        @pony_exitcode(1)
      end
    end
