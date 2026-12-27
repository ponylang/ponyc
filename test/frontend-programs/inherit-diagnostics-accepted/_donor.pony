interface \nodoc\ _A36Closure
  fun apply(x: U64): U64

trait \nodoc\ _A36Signature
  fun \nomutate\ get(): _A36Closure val

trait \nodoc\ _A36Through is _A36Donor[U64]

trait \nodoc\ _A36Donor[A: Any val] is _A36Signature
  fun \nomutate\ get(): _A36Closure val =>
    {(x: U64): U64 =>
      let increment: U64 = iftype A <: U64 then 1 else 2 end
      x + increment
    }
