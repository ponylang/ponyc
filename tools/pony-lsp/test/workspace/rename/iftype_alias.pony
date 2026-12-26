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
