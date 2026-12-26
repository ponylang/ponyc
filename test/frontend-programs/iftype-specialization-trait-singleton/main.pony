use builtin_types = "builtin"
use @pony_exitcode[None](code: I32)

trait Signature
  fun check(): U64

trait Through[A: Any val] is Group[A]

primitive \nodoc\ SignatureFirst[B: Any val] is (Signature & Group[B])
  fun check(): U64 => 11
  fun check(): U64 iftype B <: U8 => 22
  fun check(): U64 iftype B <: (U8 | U16) => 23

primitive \nodoc\ ThroughFirst[A: Any val] is (Through[A] & Group[A])

primitive \nodoc\ ThroughLast[A: Any val] is (Group[A] & Through[A])

primitive \nodoc\ GroupFirst[B: Any val] is (Group[B] & Signature)
  fun check(): U64 => 12
  fun check(): U64 iftype B <: U8 => 24
  fun check(): U64 iftype B <: (U8 | U16) => 25

primitive \nodoc\ LocalDefault[B: Any val] is Group[B]
  fun check(): U64 => 30

primitive \nodoc\ LocalSpecialization[B: Any val] is Group[B]
  fun check(): U64 iftype B <: (U8 | builtin_types.U16) => 40

primitive \nodoc\ LocalExtraSpecialization[B: Any val] is Group[B]
  fun check(): U64 iftype B <: U64 => 50

actor \nodoc\ Main
  new create(env: Env) =>
    if
      (SignatureFirst[U32].check() == 11) and
      (SignatureFirst[U8].check() == 22) and
      (SignatureFirst[U16].check() == 23) and
      (ThroughFirst[U32].check() == 10) and
      (ThroughFirst[U8].check() == 20) and
      (ThroughFirst[U16].check() == 21) and
      (ThroughLast[U32].check() == 10) and
      (ThroughLast[U8].check() == 20) and
      (ThroughLast[U16].check() == 21) and
      (GroupFirst[U32].check() == 12) and
      (GroupFirst[U8].check() == 24) and
      (GroupFirst[U16].check() == 25) and
      (LocalDefault[U32].check() == 30) and
      (LocalDefault[U8].check() == 20) and
      (LocalDefault[U16].check() == 21) and
      (LocalSpecialization[U32].check() == 10) and
      (LocalSpecialization[U8].check() == 20) and
      (LocalSpecialization[U16].check() == 40) and
      (LocalExtraSpecialization[U32].check() == 10) and
      (LocalExtraSpecialization[U8].check() == 20) and
      (LocalExtraSpecialization[U16].check() == 21) and
      (LocalExtraSpecialization[U64].check() == 50)
    then
      @pony_exitcode(0)
    else
      @pony_exitcode(1)
    end
