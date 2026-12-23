class _SrSpecialized[A]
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
