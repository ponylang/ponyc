type RenameIftypeId[X: Any #any] is X

class RenameIftypeAlias[A: Any val]
  fun inside(item: A) =>
    iftype RenameIftypeId[A] <: String val then
      item.size()
    end

  fun guarded(item: A) iftype RenameIftypeId[A] <: String val =>
    item.size()

  fun guarded(item: A) =>
    None

type RenameIftypePair[X: Any #any, Y: Any #any] is (X, Y)

class RenameIftypeTuple[A: Any val, B: Any val]
  fun inside(item: B) =>
    iftype RenameIftypePair[A, B] <: (U8, String val) then
      item.size()
    end

  fun guarded(item: B) iftype RenameIftypePair[A, B] <: (U8, String val) =>
    item.size()

  fun guarded(item: B) =>
    None

type RenameIftypeWant[X: Any #any] is (X, String val)

class RenameIftypeRight[A: Any val, B: Any val]
  fun inside(item: B) =>
    iftype (A, B) <: RenameIftypeWant[B] then
      item.size()
    end

  fun guarded(item: B) iftype (A, B) <: RenameIftypeWant[B] =>
    item.size()

  fun guarded(item: B) =>
    None

class RenameIftypeBound
  fun size(): USize => 0

class RenameIftypeSubject[A: Any #any]
  fun inside() =>
    iftype RenameIftypeId[A] <: RenameIftypeBound then None end
