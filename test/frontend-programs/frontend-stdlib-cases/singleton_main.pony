use builtin_types = "builtin"

trait SC06Signature
  fun check(): U64

trait SC06Through[A: Any val] is SC06Group[A]

primitive \nodoc\ SC06SignatureFirst[B: Any val] is (SC06Signature & SC06Group[B])
  fun check(): U64 => 11
  fun check(): U64 iftype B <: U8 => 22
  fun check(): U64 iftype B <: (U8 | U16) => 23

primitive \nodoc\ SC06ThroughFirst[A: Any val] is (SC06Through[A] & SC06Group[A])

primitive \nodoc\ SC06ThroughLast[A: Any val] is (SC06Group[A] & SC06Through[A])

primitive \nodoc\ SC06GroupFirst[B: Any val] is (SC06Group[B] & SC06Signature)
  fun check(): U64 => 12
  fun check(): U64 iftype B <: U8 => 24
  fun check(): U64 iftype B <: (U8 | U16) => 25

primitive \nodoc\ SC06LocalDefault[B: Any val] is SC06Group[B]
  fun check(): U64 => 30

primitive \nodoc\ SC06LocalSpecialization[B: Any val] is SC06Group[B]
  fun check(): U64 iftype B <: (U8 | builtin_types.U16) => 40

primitive \nodoc\ SC06LocalExtraSpecialization[B: Any val] is SC06Group[B]
  fun check(): U64 iftype B <: U64 => 50

primitive SC06Run
  fun apply(out: _SyncOut) =>
    if
      (SC06SignatureFirst[U32].check() == 11) and
      (SC06SignatureFirst[U8].check() == 22) and
      (SC06SignatureFirst[U16].check() == 23) and
      (SC06ThroughFirst[U32].check() == 10) and
      (SC06ThroughFirst[U8].check() == 20) and
      (SC06ThroughFirst[U16].check() == 21) and
      (SC06ThroughLast[U32].check() == 10) and
      (SC06ThroughLast[U8].check() == 20) and
      (SC06ThroughLast[U16].check() == 21) and
      (SC06GroupFirst[U32].check() == 12) and
      (SC06GroupFirst[U8].check() == 24) and
      (SC06GroupFirst[U16].check() == 25) and
      (SC06LocalDefault[U32].check() == 30) and
      (SC06LocalDefault[U8].check() == 20) and
      (SC06LocalDefault[U16].check() == 21) and
      (SC06LocalSpecialization[U32].check() == 10) and
      (SC06LocalSpecialization[U8].check() == 20) and
      (SC06LocalSpecialization[U16].check() == 40) and
      (SC06LocalExtraSpecialization[U32].check() == 10) and
      (SC06LocalExtraSpecialization[U8].check() == 20) and
      (SC06LocalExtraSpecialization[U16].check() == 21) and
      (SC06LocalExtraSpecialization[U64].check() == 50)
    then
      out.exit("iftype-specialization-trait-singleton", 0)
    else
      out.exit("iftype-specialization-trait-singleton", 1)
    end
