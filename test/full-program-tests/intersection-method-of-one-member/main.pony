// Each group but the last has a call through (B & A) that uses the `f` of B,
// and a type that implements only A, whose `f` has a different signature. In
// most of them, that `f` can't run the call. ponyc has to compile the program
// anyway. `both` has to come before `only_a` (`only_b` in the last group). If
// ponyc finds the type that implements one trait first, a group tests nothing.
trait val ResultA
  fun f(): Any val

trait val ResultB
  fun f(): U8

class val ResultBoth is (ResultA & ResultB)
  fun f(): U8 => 1

class val ResultOnlyA is ResultA
  fun f(): String => "a"

primitive Result
  fun apply(): Bool =>
    let b = both(ResultBoth)
    let a = only_a()
    b and a

  fun both(x: (ResultB & ResultA)): Bool =>
    x.f() == 1

  fun only_a(): Bool =>
    let a: ResultA = ResultOnlyA
    match a.f()
    | let s: String => s == "a"
    else false
    end

trait val TupleResultA
  fun f(): Any val

trait val TupleResultB
  fun f(): (U8, U8)

class val TupleResultBoth is (TupleResultA & TupleResultB)
  fun f(): (U8, U8) => (1, 2)

class val TupleResultOnlyA is TupleResultA
  fun f(): (U8, String) => (1, "b")

primitive TupleResult
  fun apply(): Bool =>
    let b = both(TupleResultBoth)
    let a = only_a()
    b and a

  fun both(x: (TupleResultB & TupleResultA)): Bool =>
    x.f()._2 == 2

  fun only_a(): Bool =>
    let a: TupleResultA = TupleResultOnlyA
    match a.f()
    | (let n: U8, let s: String) => s == "b"
    else false
    end

trait val ParameterA
  fun f(x: U8): U8

trait val ParameterB
  fun f(x: (U8 | None)): U8

class val ParameterBoth is (ParameterA & ParameterB)
  fun f(x: (U8 | None)): U8 => 3

class val ParameterOnlyA is ParameterA
  fun f(x: U8): U8 => x

primitive Parameter
  fun apply(): Bool =>
    let b = both(ParameterBoth)
    let a = only_a()
    b and a

  fun both(x: (ParameterB & ParameterA)): Bool =>
    x.f(None) == 3

  fun only_a(): Bool =>
    let a: ParameterA = ParameterOnlyA
    a.f(4) == 4

trait val TupleParameterA
  fun f(x: (U8, U8)): U8

trait val TupleParameterB
  fun f(x: Any val): U8

class val TupleParameterBoth is (TupleParameterA & TupleParameterB)
  fun f(x: Any val): U8 => 5

class val TupleParameterOnlyA is TupleParameterA
  fun f(x: (U8, U8)): U8 => x._2

primitive TupleParameter
  fun apply(): Bool =>
    let b = both(TupleParameterBoth)
    let a = only_a()
    b and a

  fun both(x: (TupleParameterB & TupleParameterA)): Bool =>
    x.f("s") == 5

  fun only_a(): Bool =>
    let a: TupleParameterA = TupleParameterOnlyA
    a.f((6, 7)) == 7

trait val UnionParameterA
  fun f(x: (U8, U8)): U8

trait val UnionParameterB
  fun f(x: ((U8, U8) | None)): U8

class val UnionParameterBoth is (UnionParameterA & UnionParameterB)
  fun f(x: ((U8, U8) | None)): U8 => 10

class val UnionParameterOnlyA is UnionParameterA
  fun f(x: (U8, U8)): U8 => x._2

primitive UnionParameter
  fun apply(): Bool =>
    let b = both(UnionParameterBoth)
    let a = only_a()
    b and a

  fun both(x: (UnionParameterB & UnionParameterA)): Bool =>
    x.f(None) == 10

  fun only_a(): Bool =>
    let a: UnionParameterA = UnionParameterOnlyA
    a.f((11, 12)) == 12

trait val FloatResultA
  fun f(): Any val

trait val FloatResultB
  fun f(): F64

class val FloatResultBoth is (FloatResultA & FloatResultB)
  fun f(): F64 => 1.5

class val FloatResultOnlyA is FloatResultA
  fun f(): U8 => 15

primitive FloatResult
  fun apply(): Bool =>
    let b = both(FloatResultBoth)
    let a = only_a()
    b and a

  fun both(x: (FloatResultB & FloatResultA)): Bool =>
    x.f() == 1.5

  fun only_a(): Bool =>
    let a: FloatResultA = FloatResultOnlyA
    match a.f()
    | let n: U8 => n == 15
    else false
    end

trait val TupleSizeA
  fun f(): Any val

trait val TupleSizeB
  fun f(): (U8, U8)

class val TupleSizeBoth is (TupleSizeA & TupleSizeB)
  fun f(): (U8, U8) => (1, 2)

class val TupleSizeOnlyA is TupleSizeA
  fun f(): (U8, U8, U8) => (1, 2, 16)

primitive TupleSize
  fun apply(): Bool =>
    let b = both(TupleSizeBoth)
    let a = only_a()
    b and a

  fun both(x: (TupleSizeB & TupleSizeA)): Bool =>
    x.f()._2 == 2

  fun only_a(): Bool =>
    let a: TupleSizeA = TupleSizeOnlyA
    match a.f()
    | (let m: U8, let n: U8, let o: U8) => o == 16
    else false
    end

trait val UnionOfTuplesA
  fun f(x: (U8, U8)): U8

trait val UnionOfTuplesB
  fun f(x: ((U8, U8) | (U8, None))): U8

class val UnionOfTuplesBoth is (UnionOfTuplesA & UnionOfTuplesB)
  fun f(x: ((U8, U8) | (U8, None))): U8 => 17

class val UnionOfTuplesOnlyA is UnionOfTuplesA
  fun f(x: (U8, U8)): U8 => x._2

primitive UnionOfTuples
  fun apply(): Bool =>
    let b = both(UnionOfTuplesBoth)
    let a = only_a()
    b and a

  fun both(x: (UnionOfTuplesB & UnionOfTuplesA)): Bool =>
    x.f((U8(1), None)) == 17

  fun only_a(): Bool =>
    let a: UnionOfTuplesA = UnionOfTuplesOnlyA
    a.f((18, 19)) == 19

trait val UnionOfNumbersA
  fun f(x: U8): U8

trait val UnionOfNumbersB
  fun f(x: (U8 | U16)): U8

class val UnionOfNumbersBoth is (UnionOfNumbersA & UnionOfNumbersB)
  fun f(x: (U8 | U16)): U8 => 20

class val UnionOfNumbersOnlyA is UnionOfNumbersA
  fun f(x: U8): U8 => x

primitive UnionOfNumbers
  fun apply(): Bool =>
    let b = both(UnionOfNumbersBoth)
    let a = only_a()
    b and a

  fun both(x: (UnionOfNumbersB & UnionOfNumbersA)): Bool =>
    x.f(U16(1)) == 20

  fun only_a(): Bool =>
    let a: UnionOfNumbersA = UnionOfNumbersOnlyA
    a.f(21) == 21

trait val SecondParameterA
  fun f(w: U8, x: U8): U8

trait val SecondParameterB
  fun f(w: U8, x: (U8 | None)): U8

class val SecondParameterBoth is (SecondParameterA & SecondParameterB)
  fun f(w: U8, x: (U8 | None)): U8 => w

class val SecondParameterOnlyA is SecondParameterA
  fun f(w: U8, x: U8): U8 => w + x

primitive SecondParameter
  fun apply(): Bool =>
    let b = both(SecondParameterBoth)
    let a = only_a()
    b and a

  fun both(x: (SecondParameterB & SecondParameterA)): Bool =>
    x.f(22, None) == 22

  fun only_a(): Bool =>
    let a: SecondParameterA = SecondParameterOnlyA
    a.f(20, 3) == 23

// The program has no value of this type, so each value of the union is a U8.
trait val NotImplemented

trait val NumberInUnionA
  fun f(x: U8): U8

trait val NumberInUnionB
  fun f(x: (U8 | NotImplemented)): U8

class val NumberInUnionBoth is (NumberInUnionA & NumberInUnionB)
  fun f(x: (U8 | NotImplemented)): U8 => 24

class val NumberInUnionOnlyA is NumberInUnionA
  fun f(x: U8): U8 => x

primitive NumberInUnion
  fun apply(): Bool =>
    let b = both(NumberInUnionBoth)
    let a = only_a()
    b and a

  fun both(x: (NumberInUnionB & NumberInUnionA)): Bool =>
    x.f(U8(1)) == 24

  fun only_a(): Bool =>
    let a: NumberInUnionA = NumberInUnionOnlyA
    a.f(25) == 25

// U8 is the only type in the program that has both of these.
interface val HasMin
  fun min(y: U8): U8

interface val HasMax
  fun max(y: U8): U8

trait val NumberInIsectA
  fun f(x: U8): U8

trait val NumberInIsectB
  fun f(x: (HasMin & HasMax)): U8

class val NumberInIsectBoth is (NumberInIsectA & NumberInIsectB)
  fun f(x: (HasMin & HasMax)): U8 => 26

class val NumberInIsectOnlyA is NumberInIsectA
  fun f(x: U8): U8 => x

primitive NumberInIsect
  fun apply(): Bool =>
    let b = both(NumberInIsectBoth)
    let a = only_a()
    b and a

  fun both(x: (NumberInIsectB & NumberInIsectA)): Bool =>
    x.f(U8(1)) == 26

  fun only_a(): Bool =>
    let a: NumberInIsectA = NumberInIsectOnlyA
    a.f(27) == 27

trait val PartialA
  fun f(): U8 ?

trait val PartialB
  fun f(): U8

class val PartialBoth is (PartialA & PartialB)
  fun f(): U8 => 6

class val PartialOnlyA is PartialA
  fun f(): U8 ? => error

primitive Partial
  fun apply(): Bool =>
    let b = both(PartialBoth)
    let a = only_a()
    b and a

  fun both(x: (PartialB & PartialA)): Bool =>
    x.f() == 6

  fun only_a(): Bool =>
    let a: PartialA = PartialOnlyA
    try
      a.f()?
      false
    else
      true
    end

// In the groups from here on, no type implements both traits. The program can
// still name the intersection in a match.
trait val CountA
  fun f(x: U8): U8

trait val CountB
  fun f(x: U8, y: U8): U8

class val CountOnlyA is CountA
  fun f(x: U8): U8 => x

primitive Count
  fun apply(): Bool =>
    let b = both(None)
    let a = only_a()
    b and a

  fun both(x: ((CountB & CountA) | None)): Bool =>
    match x
    | let y: (CountB & CountA) => y.f(1, 2) == 3
    else true
    end

  fun only_a(): Bool =>
    let a: CountA = CountOnlyA
    a.f(9) == 9

trait val EmptyP
trait val EmptyQ

trait val EmptyA
  fun f(x: U8): U8

trait val EmptyB
  fun f(x: (EmptyP & EmptyQ)): U8

class val EmptyOnlyA is EmptyA
  fun f(x: U8): U8 => x

// The parameter of EmptyB's `f` is a type that the program has no value of.
primitive Empty
  fun apply(): Bool =>
    let b = both(None, None)
    let a = only_a()
    b and a

  fun both(x: ((EmptyB & EmptyA) | None), z: ((EmptyP & EmptyQ) | None)): Bool
  =>
    match (x, z)
    | (let y: (EmptyB & EmptyA), let w: (EmptyP & EmptyQ)) => y.f(w) == 3
    else true
    end

  fun only_a(): Bool =>
    let a: EmptyA = EmptyOnlyA
    a.f(28) == 28

struct Point
  var x: U8 = 13

trait val StructResultA
  fun f(): Point

trait val StructResultB
  fun f(): (U8, U8)

class val StructResultOnlyA is StructResultA
  fun f(): Point => Point

primitive StructResult
  fun apply(): Bool =>
    let b = both(None)
    let a = only_a()
    b and a

  fun both(x: ((StructResultB & StructResultA) | None)): Bool =>
    match x
    | let y: (StructResultB & StructResultA) =>
      call[(StructResultB & StructResultA)](y)
    else true
    end

  // A call on the intersection itself is an error.
  fun call[T: StructResultB](x: T): Bool =>
    x.f()._2 == 3

  fun only_a(): Bool =>
    let a: StructResultA = StructResultOnlyA
    a.f().x == 13

trait val ConstructorA
  new val f()

trait val ConstructorB
  fun f(): Any val

class val ConstructorOnlyA is ConstructorA
  new val f() => None
  fun n(): U8 => 14

primitive Constructor
  fun apply(): Bool =>
    let b = both(None)
    let a = only_a()
    b and a

  fun both(x: ((ConstructorB & ConstructorA) | None)): Bool =>
    match x
    | let y: (ConstructorB & ConstructorA) =>
      call[(ConstructorB & ConstructorA)](y)
    else true
    end

  // A call on the intersection itself is an error.
  fun call[T: ConstructorB](x: T): Bool =>
    x.f() is None

  fun only_a(): Bool =>
    let a: ConstructorA = ConstructorOnlyA.f()
    match a
    | let o: ConstructorOnlyA => o.n() == 14
    else false
    end

// ponyc checks `call` with T as a ConstructorCallB, so `t.f()` is a call of its
// `fun`. When it generates `call`, T is the intersection, and `t.f()` finds the
// constructor of ConstructorCallA.
trait ConstructorCallA
  new val f()

trait ConstructorCallB
  fun ref f(): Any val

class ConstructorCallOnlyB is ConstructorCallB
  fun ref f(): Any val => "b"

primitive ConstructorCall
  fun apply(): Bool =>
    let b = call[(ConstructorCallA & ConstructorCallB)](None)
    let a = only_b()
    b and a

  fun call[T: ConstructorCallB](x: (T | None)): Bool =>
    match x
    | let t: T => t.f() is None
    else true
    end

  fun only_b(): Bool =>
    let b: ConstructorCallB = ConstructorCallOnlyB
    match b.f()
    | let s: String => s == "b"
    else false
    end

actor Main
  new create(env: Env) =>
    if Result() and TupleResult() and Parameter() and TupleParameter() and
      UnionParameter() and FloatResult() and TupleSize() and
      UnionOfTuples() and UnionOfNumbers() and SecondParameter() and
      NumberInUnion() and NumberInIsect() and Partial() and Count() and
      Empty() and StructResult() and Constructor() and ConstructorCall()
    then
      env.exitcode(1)
    end
