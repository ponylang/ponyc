class _DsSpecialized[A]
  fun kind(): U32 =>
    let x: U32 = 1
    x

  fun between(): U32 =>
    kind()

  fun kind(): U32 iftype A <: U8 =>
    if true then
      2
    else
      3
    end

  fun last(): U32 =>
    4

class _DsInheritsSpecialized[A] is _DsLaterTrait[A]
  new create() =>
    None

  new create() iftype A <: U8 =>
    None

trait _DsLaterTrait[A]
  fun inherited(): U32 =>
    1

  fun inherited(): U32 iftype A <: U8 =>
    2
