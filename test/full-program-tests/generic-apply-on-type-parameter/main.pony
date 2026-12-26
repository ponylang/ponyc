// Calls a generic apply through a type parameter, as in `A[U8](1)`. That
// creates an A, and passes the type argument to apply.

trait HasApply
  new val create()
  fun apply[X: Any val](x: X): X => x

trait HasApplyAndArgument
  new val create(n: U8 = 50)
  fun apply[X: Any val](x: X): X

class val Same is HasApply
  new val create() => None

class val AddsOne is HasApply
  new val create() => None
  fun apply[X: Any val](x: X): X => iftype X <: U8 then x + 1 else x end

class val AddsN is HasApplyAndArgument
  let _n: U8
  new val create(n: U8 = 5) => _n = n
  fun apply[X: Any val](x: X): X => iftype X <: U8 then x + _n else x end

class Calls[A: HasApply val, B: HasApplyAndArgument val]
  let field: U8 = A[U8](1)

  fun number(): U8 => A[U8](2)
  fun string(): String => A[String]("text")
  fun named(): U8 => A[U8](where x = 3)
  fun default_argument(): U8 => B[U8](4)
  fun argument(): U8 => B(3)[U8](4)
  fun of_method[C: A](): U8 => C[U8](5)
  fun in_lambda(): U8 => {(): U8 => A[U8](6)}()
  fun in_default(x: U8 = A[U8](7)): U8 => x

actor Main
  new create(env: Env) =>
    let same = Calls[Same, AddsN]
    env.out.print("same " + same.number().string())
    env.out.print("same " + same.string())

    let adds = Calls[AddsOne, AddsN]
    env.out.print("field " + adds.field.string())
    env.out.print("number " + adds.number().string())
    env.out.print("string " + adds.string())
    env.out.print("named " + adds.named().string())
    env.out.print("default argument " + adds.default_argument().string())
    env.out.print("argument " + adds.argument().string())
    env.out.print("of method " + adds.of_method[AddsOne]().string())
    env.out.print("in lambda " + adds.in_lambda().string())
    env.out.print("in default " + adds.in_default().string())
