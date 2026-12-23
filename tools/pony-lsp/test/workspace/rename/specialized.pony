trait RenameSpecialized[A]
  fun part(): U32 =>
    1

  fun plain(): U32 =>
    part()

  fun part(): U32 iftype A <: U8 =>
    2

class RenameInherits is RenameSpecialized[U8]
  fun own(): U32 =>
    part() + plain()

class RenameGeneric[A] is RenameSpecialized[A]
  fun own(): U32 =>
    part() + plain()

class RenameLiteral[RenameType]
  fun literal(): U32 =>
    let l =
      object
        new make() => None
        fun value(): U32 => 1
      end
    l.value()

  fun renameType(a: RenameType): RenameType => consume a

  fun inferred(a: RenameType) =>
    let b = renameType(consume a)

trait RenameVersions
  fun pick[A: Any val](): U32 => 0
  fun pick[A: Any val](): U32 iftype A <: U8 => 1
  fun pick[A: Any val](): U32 iftype A <: U16 => 2

class RenameOneVersion is RenameVersions
  fun pick[A: Any val](): U32 iftype A <: U16 => 3
  fun call(): U32 => pick[U8]()
