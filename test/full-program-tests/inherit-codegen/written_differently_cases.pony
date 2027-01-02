// Two traits write the types of the same methods differently. The class gets
// the same values from a call through either trait, and through one that
// provides both.
interface val C13W
  fun w(): U32

interface val C13H
  fun w(): U32

class val C13One is C13W
  fun w(): U32 => 1

class val C13Two is C13H
  fun w(): U32 => 2

type C13W1 is (C13W, U32)
type C13H1 is (C13H, U32)

trait C13T1
  fun take(x: ((C13W1 | C13H1), U32)): U32
  fun give(): ((C13W1 | C13H1), U32)
  fun sum(a: Array[(C13W1 | C13H1)]): U32
  fun either(x: (U32 | None | (U8, U32))): U32

trait C13T2
  fun take(x: (((C13W | C13H), U32), U32)): U32
  fun give(): (((C13W | C13H), U32), U32)
  fun sum(a: Array[((C13W | C13H), U32)]): U32
  fun either(x: ((U8, U32) | None | U32)): U32

trait C13T3 is (C13T1 & C13T2)

class C13C is C13T3
  fun take(x: (((C13H | C13W), U32), U32)): U32 =>
    (x._1._1.w() * 100) + (x._1._2 * 10) + x._2

  fun give(): ((C13H1 | C13W1), U32) => ((C13Two, 3), 4)

  fun sum(a: Array[(C13H1 | C13W1)]): U32 =>
    var s: U32 = 0
    for (x, n) in a.values() do
      s = (s * 10) + x.w() + n
    end
    s

  fun either(x: (None | U32 | (U8, U32))): U32 =>
    match \exhaustive\ x
    | None => 1
    | let n: U32 => n
    | (let a: U8, let b: U32) => a.u32() * b
    end

// A body can come from one trait through type arguments that are written
// differently.
trait C13T4[A: Any val]
  fun first(a: Array[A] val): A ? => a(0)?
  fun which(x: Any val): String =>
    match x
    | let a: Array[A] val => "array of " + a.size().string()
    | let a: A => "element"
    else
      "other"
    end

class C13Same is
  (C13T4[((C13W1 | C13H1), U32)] & C13T4[(((C13W | C13H), U32), U32)])

class C13Swapped is
  (C13T4[(((C13W | C13H), U32), U32)] & C13T4[((C13W1 | C13H1), U32)])

primitive C13
  fun run(): String =>
    let one: C13W1 = (C13One, 5)
    let two: C13H1 = (C13Two, 6)
    let a = [as (C13W1 | C13H1): one; two]
    let c: C13C = C13C
    let t1: C13T1 = c
    let t2: C13T2 = c
    let t3: C13T3 = c
    " ".join([
      t1.take((one, 7)); t2.take((two, 8)); t3.take((two, 9))
      given(t1.give()); given(t2.give()); given(t3.give())
      t1.sum(a); t2.sum(a); t3.sum(a)
      t1.either((3, 4)); t2.either(None); t2.either((3, 4)); t3.either(U32(9))
    ].values())

  fun given(x: (((C13W | C13H), U32), U32)): U32 =>
    (x._1._1.w() * 100) + (x._1._2 * 10) + x._2

  fun bodies(): String =>
    let a: Array[((C13W1 | C13H1), U32)] val = [((C13Two, 5), 6)]
    " ".join([body(C13Same, a); body(C13Swapped, a)].values())

  fun body(
    t: (C13T4[((C13W1 | C13H1), U32)] & C13T4[(((C13W | C13H), U32), U32)]),
    a: Array[(((C13W | C13H), U32), U32)] val)
    : String
  =>
    let x = try t.first(a)? else ((C13One, 0), 0) end
    given(x).string() + " " + t.which(a) + " " + t.which(x) + " " +
      t.which(a.size())
