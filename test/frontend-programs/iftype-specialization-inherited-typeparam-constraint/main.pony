use @pony_exitcode[None](code: I32)

// A type inherits methods with an iftype specialization. In each one, the
// constraint or default argument of a type parameter mentions the type
// parameter in the guard.

interface val Named
  fun name(): String

primitive A is Named
  fun name(): String => "A"

trait Constraint
  fun f[X: Any val, Y: X](x: X, y: Y): String => "other"
  fun f[X: Any val, Y: X](x: X, y: Y): String iftype X <: Named =>
    let z: X = y
    x.name() + z.name() + y.name()

trait Nested
  fun f[X: Any val, Y: Array[X] val](y: Y): USize => 0
  fun f[X: Any val, Y: Array[X] val](y: Y): USize iftype X <: U8 => y.size()

trait Default
  fun f[X: Any val, Y: Any val = Array[X] val](): U8 => 0
  fun f[X: Any val, Y: Any val = Array[X] val](): U8 iftype X <: U8 => 1

trait TwoClauses[T: Any val]
  fun f[X: Any val, Y: X](): U8 => 0
  fun f[X: Any val, Y: X](): U8 iftype T <: U8 and X <: U8 => 1

trait Either
  fun f[X: Any val, Y: X](): U8 => 0
  fun f[X: Any val, Y: X](): U8 iftype X <: U8 or X <: U16 => 1

trait OtherConstraint
  fun f[X: Any val, Z: Any val, Y: Array[Z] val](): U8 => 0
  fun f[X: Any val, Z: Any val, Y: Array[Z] val](): U8 iftype X <: U8 => 1

trait Subtrait is Constraint

primitive InheritsConstraint is Subtrait
primitive InheritsNested is Nested
primitive InheritsDefault is Default
primitive InheritsTrueClause is TwoClauses[U8]
primitive InheritsFalseClause is TwoClauses[U16]
primitive InheritsBothClauses[T: Any val] is TwoClauses[T]
primitive InheritsEither is Either
primitive InheritsOtherConstraint is OtherConstraint

primitive OwnUnguarded is Either
  fun f[X: Any val, Y: X](): U8 => 5

actor Main
  new create(env: Env) =>
    let literal = object is Constraint end

    if
      (InheritsConstraint.f[A, A](A, A) == "AAA") and
      (InheritsConstraint.f[U8, U8](1, 2) == "other") and
      (literal.f[A, A](A, A) == "AAA") and
      (InheritsNested.f[U8, Array[U8] val]([1; 2]) == 2) and
      (InheritsNested.f[U16, Array[U16] val]([1; 2]) == 0) and
      (InheritsDefault.f[U8]() == 1) and
      (InheritsDefault.f[U16]() == 0) and
      (InheritsTrueClause.f[U8, U8]() == 1) and
      (InheritsTrueClause.f[U16, U16]() == 0) and
      (InheritsFalseClause.f[U8, U8]() == 0) and
      (InheritsBothClauses[U8].f[U8, U8]() == 1) and
      (InheritsBothClauses[U16].f[U8, U8]() == 0) and
      (InheritsEither.f[U8, U8]() == 1) and
      (InheritsEither.f[U16, U16]() == 1) and
      (InheritsEither.f[U32, U32]() == 0) and
      (InheritsOtherConstraint.f[U8, U8, Array[U8] val]() == 1) and
      (InheritsOtherConstraint.f[U16, U8, Array[U8] val]() == 0) and
      (OwnUnguarded.f[U8, U8]() == 1) and
      (OwnUnguarded.f[U32, U32]() == 5)
    then
      @pony_exitcode(42)
    end
