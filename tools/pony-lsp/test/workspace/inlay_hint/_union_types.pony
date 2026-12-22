class _UnionTypes
  """
  Tests for cap hints on union and tuple type annotations.
  """
  fun demo() =>
    // hints: " val" (U32), " val" (None)
    let u: (U32 | None) = 0
    // hints: " val" (U32), " val" (Bool)
    let t: (U32, Bool) = (0, false)
    // hints: " box" (Stringable), " box" (_Named)
    let i: (Stringable & _Named) = _Name
    None

actor _BeNewExclusion
  be run(x: String) =>
    None

  new create(x: U32) =>
    None

interface box _Named
  fun name(): String

primitive _Name is (Stringable & _Named)
  fun name(): String => "name"
  fun string(): String iso^ => name().clone()
