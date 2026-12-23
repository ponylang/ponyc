class _HintInherits[A] is _HintSpecialized[A]
  fun kind(): U32 iftype A <: U8 =>
    let first = U32(1)
    first

  fun box later(): U32 val =>
    let second = U32(2)
    second

class _HintVersions[A]
  fun box kind(): None val =>
    let third = U32(3)

  fun between(): U32 =>
    let fourth = U32(4)
    fourth

  fun box kind() iftype A <: U8 =>
    let fifth = U32(5)
