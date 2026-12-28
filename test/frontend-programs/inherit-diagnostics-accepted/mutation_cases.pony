trait A35Sig
  fun \nomutate\ get(): U64

trait A35Through is A35T

trait A35T is A35Sig
  fun \nomutate\ get(): U64 => U64(1) + 2
  fun mk(): A35T val => object is (A35Through & A35T) end

class A35C is A35T
  new create() => None

primitive A35Run
  fun apply(env: Env) =>
    _P(env,
      "mutation-annotated-signature-on-trait-literal-built-in-trait",
      A35C.mk().get().string())

primitive \nodoc\ A36Run
  fun apply(env: Env) =>
    let through_both = object is (_A36Through & _A36Donor[U64]) end
    let alone = object is _A36Donor[U64] end
    let other = object is _A36Donor[U8] end
    let a = through_both.get()
    let b = alone.get()
    let c = other.get()
    _P(env,
      "mutation-nomutate-default-shares-lambda-through-two-traits",
      (a is b).string())
    _P(env,
      "mutation-nomutate-default-shares-lambda-through-two-traits",
      (a is c).string())
    _P(env,
      "mutation-nomutate-default-shares-lambda-through-two-traits",
      a(4).string())
    _P(env,
      "mutation-nomutate-default-shares-lambda-through-two-traits",
      b(4).string())
    _P(env,
      "mutation-nomutate-default-shares-lambda-through-two-traits",
      c(4).string())
