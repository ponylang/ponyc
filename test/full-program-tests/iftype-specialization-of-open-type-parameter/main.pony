// The methods have type parameters with no constraint, or with a capability set
// in their constraint, and `iftype` specializations that narrow them.

use @pony_exitcode[None](code: I32)

class Unconstrained
  fun one[A](): U8 => 0
  fun one[A](): U8 iftype A <: U8 => 1
  fun one[A](): U8 iftype A <: String => 2

  // The first guard doesn't match A = U8 and B = U16.
  fun two[A, B](): U8 => 0
  fun two[A, B](): U8 iftype B <: A => 1
  fun two[A, B](): U8 iftype A <: U8 and B <: U16 => 2
  fun two[A, B](): U8 iftype B <: String => 3

  fun dependent[A, B: A](): U8 => 0
  fun dependent[A, B: A](): U8 iftype A <: (U8 | U16) => 1
  fun dependent[A, B: A](): U8 iftype B <: String => 2

  fun either[A](): U8 => 0
  fun either[A](): U8 iftype A <: U8 or A <: U16 => 1

class OfClass[A]
  fun f[B](): U8 => 0
  fun f[B](): U8 iftype B <: A => 1
  fun f[B](): U8 iftype B <: String => 2

class Sets
  fun any[A: Any #any](): U8 => 0
  fun any[A: Any #any](): U8 iftype A <: Array[U8] ref => 1
  fun any[A: Any #any](): U8 iftype A <: Array[U8] val => 2
  fun any[A: Any #any](): U8 iftype A <: Array[U8] tag => 3

  fun read[A: Stringable #read](a: A): USize => 0
  fun read[A: Stringable #read](a: A): USize iftype A <: String val =>
    a.size()
  fun read[A: Stringable #read](a: A): USize iftype A <: String box =>
    a.size() * 10

  fun share[A: Any #share](): U8 => 0
  fun share[A: Any #share](): U8 iftype A <: U8 => 1

  fun send[A: Any #send](): U8 => 0
  fun send[A: Any #send](): U8 iftype A <: String iso => 1

  fun alias[A: Any #alias, B: A](): U8 => 0
  fun alias[A: Any #alias, B: A](): U8 iftype A <: String ref => 1

trait HasSpecialization
  fun f[A](): U8 => 0
  fun f[A](): U8 iftype A <: (U8 | U16) => 1

  fun g[A: Any #read](): U8 => 0
  fun g[A: Any #read](): U8 iftype A <: (U8 | U16) => 1

class Inherits is HasSpecialization

class Adds is HasSpecialization
  fun f[A](): U8 iftype A <: U8 => 2
  fun g[A: Any #read](): U8 iftype A <: U8 => 2

// The constraint of B names A, whose capability is narrower here than in the
// trait.
trait OfShareable[X: Any #share]
  fun f[A: X, B: Array[A] #read](b: B): U8 => 0
  fun f[A: X, B: Array[A] #read](b: B): U8 iftype B <: Array[A] val => 1

class OfVal[Y: Any val] is OfShareable[Y]

actor Main
  var _check: I32 = 0
  var _failed: Bool = false

  new create(env: Env) =>
    let u = Unconstrained
    check(u.one[U8](), 1)
    check(u.one[String](), 2)
    check(u.one[String ref](), 0)
    check(u.two[U8, U8](), 1)
    check(u.two[U8, U16](), 2)
    check(u.two[U8, String](), 3)
    check(u.two[U16, U8](), 0)
    check(u.dependent[U8, U8](), 1)
    check(u.dependent[String, String](), 2)
    check(u.either[U16](), 1)
    check(u.either[U32](), 0)

    check(OfClass[U8].f[U8](), 1)
    check(OfClass[U8].f[String](), 2)
    check(OfClass[U8].f[U16](), 0)

    let s = Sets
    check(s.any[Array[U8] ref](), 1)
    check(s.any[Array[U8] val](), 2)
    check(s.any[Array[U8] tag](), 3)
    check(s.any[Array[U8] iso](), 0)
    check(s.read[String val]("abc").u8(), 3)
    check(s.read[String box]("abc").u8(), 30)
    check(s.read[U8](1).u8(), 0)
    check(s.share[U8](), 1)
    check(s.share[String](), 0)
    check(s.send[String iso](), 1)
    check(s.send[String val](), 0)
    check(s.alias[String ref, String ref](), 1)
    check(s.alias[String box, String box](), 0)

    let i: HasSpecialization = Inherits
    let a: HasSpecialization = Adds
    check(i.f[U8](), 1)
    check(i.f[String](), 0)
    check(i.g[U16](), 1)
    check(i.g[String box](), 0)
    check(a.f[U8](), 2)
    check(a.f[U16](), 1)
    check(a.f[String](), 0)
    check(a.g[U8](), 2)
    check(a.g[U16](), 1)
    check(a.g[String box](), 0)

    let v: OfVal[(U8 | U16)] = OfVal[(U8 | U16)]
    check(v.f[U8, Array[U8] val](recover val Array[U8] end), 1)
    check(v.f[U8, Array[U8] ref](Array[U8]), 0)

  // The exit code is the number of the first check that fails.
  fun ref check(value: U8, expected: U8) =>
    _check = _check + 1

    if (value != expected) and not _failed then
      _failed = true
      @pony_exitcode(_check)
    end
