use "other"

trait RenameNamed
  fun title(): String => "?"

trait RenameTitled
  fun title(): String

trait RenameLoud is RenameNamed

class RenameDog is RenameNamed
  fun title(): String => "dog"

class RenameLoudDog is RenameLoud
  fun title(): String => "DOG"

trait RenameCat is (RenameNamed & RenameTitled)

class RenameBook is RenameTitled
  fun title(): String => "book"

class RenameUnrelated
  fun title(): String => "other"

class RenameElsewhere is RenameInOtherPackage
  fun title(): String => "elsewhere"

class RenameOverridesUser
  fun use_all(named: RenameNamed, other: RenameUnrelated, cat: RenameCat): String =>
    let literal =
      object is RenameNamed
        fun title(): String => "literal"
      end
    named.title() + other.title() + literal.title() + cat.title()

  fun elsewhere(other: RenameInOtherPackage): String =>
    other.title()

class RenameOverridesStdlib is Stringable
  fun string(): String iso^ => "".clone()

trait RenameMaker
  new iso create()

class RenameMade is RenameMaker

interface RenameSized
  fun length(): U32

class RenameFits
  fun length(): U32 => 1

trait tag RenameWorker
  be work()

trait RenameGenericTrait[A]
  new ref make(a: U32)
  fun pick(a: U32): U32 => a

type RenameBoth is (RenameGenericTrait[U8] & RenameSized)

actor RenameActor is RenameWorker
  be work() => None

class RenameAliased is RenameBoth
  new ref make(a: U32) => None
  fun pick(a: U32): U32 => a + 1
  fun length(): U32 => 2

class RenameCircle
  fun area(): U32 => 3

class RenameSquare
  fun area(): U32 => 4

class RenameTriangle
  fun area(): U32 => 1
  fun size(): USize => 3

type RenameShape is (RenameCircle | RenameSquare)

class RenameShapes
  let _shape: RenameShape = RenameCircle

  fun area(): U32 => _shape.area()

  fun corners(x: (RenameTriangle | Array[U8])): USize => x.size()
