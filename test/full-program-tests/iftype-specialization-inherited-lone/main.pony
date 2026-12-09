use @pony_exitcode[None](code: I32)

// Each type gets an `iftype` specialization of check() from a trait that
// has no default for it. The specialization must join the type's default,
// wherever that default comes from.

trait U8Check[A: Any val]
  fun check(): U64 iftype A <: U8 => 1

trait U16Check[A: Any val]
  fun check(): U64 iftype A <: U16 => 2

trait DefaultCheck
  fun check(): U64 => 4

trait Both[A: Any val] is (DefaultCheck & U8Check[A])

trait Left[A: Any val] is U8Check[A]

trait Right[A: Any val] is U8Check[A]

interface U8CheckInterface[A: Any val]
  fun check(): U64 iftype A <: U8 => 1

primitive \nodoc\ OwnDefault[A: Any val] is U8Check[A]
  fun check(): U64 => 0

primitive \nodoc\ DefaultFirst[A: Any val] is (DefaultCheck & U8Check[A])

primitive \nodoc\ SpecializationFirst[A: Any val] is
  (U8Check[A] & DefaultCheck)

primitive \nodoc\ TwoSpecializations[A: Any val] is
  (U8Check[A] & U16Check[A])
  fun check(): U64 => 0

primitive \nodoc\ InheritedDefaultLocalSpecialization[A: Any val] is
  (DefaultCheck & U8Check[A])
  fun check(): U64 iftype A <: U16 => 3

primitive \nodoc\ ThroughTrait[A: Any val] is Both[A]

primitive \nodoc\ Diamond[A: Any val] is (Left[A] & Right[A])
  fun check(): U64 => 0

primitive \nodoc\ FromInterface[A: Any val] is U8CheckInterface[A]
  fun check(): U64 => 0

actor \nodoc\ Main
  new create(env: Env) =>
    let through: Both[U8] val = ThroughTrait[U8]

    if
      (OwnDefault[U8].check() == 1) and
      (OwnDefault[U32].check() == 0) and
      (DefaultFirst[U8].check() == 1) and
      (DefaultFirst[U32].check() == 4) and
      (SpecializationFirst[U8].check() == 1) and
      (SpecializationFirst[U32].check() == 4) and
      (TwoSpecializations[U8].check() == 1) and
      (TwoSpecializations[U16].check() == 2) and
      (TwoSpecializations[U32].check() == 0) and
      (InheritedDefaultLocalSpecialization[U8].check() == 1) and
      (InheritedDefaultLocalSpecialization[U16].check() == 3) and
      (InheritedDefaultLocalSpecialization[U32].check() == 4) and
      (ThroughTrait[U8].check() == 1) and
      (ThroughTrait[U32].check() == 4) and
      (through.check() == 1) and
      (Diamond[U8].check() == 1) and
      (Diamond[U32].check() == 0) and
      (FromInterface[U8].check() == 1) and
      (FromInterface[U32].check() == 0)
    then
      @pony_exitcode(0)
    else
      @pony_exitcode(1)
    end
