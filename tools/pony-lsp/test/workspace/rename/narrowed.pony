class RenameNarrowed[A: Stringable val]
  fun inside(item: A) =>
    iftype A <: String val then
      let fn = {(x: A): A => x }
      fn(item)
      object
        let _item: A = item
        fun get(): A => _item
      end
    end

trait RenameNarrowedTrait[A: Stringable val]
  fun inside(item: A) =>
    iftype A <: String val then
      let fn = {(x: A): A => x }
      fn(item)
    end

class RenameNarrowedInherits is RenameNarrowedTrait[String]
