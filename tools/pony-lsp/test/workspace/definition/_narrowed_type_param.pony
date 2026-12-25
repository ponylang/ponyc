class _NarrowedTypeParam[A: Stringable val]
  fun outside(item: A) =>
    None

  fun inside(item: A) =>
    iftype A <: String val then
      let text: A = item
      iftype A <: String val then
        let inner: A = item
      end
    end

  fun guarded[B: Any val](item: B) iftype B <: U8 =>
    let same = {(copy: B): B => copy }
    same(item)

  fun guarded[B: Any val](item: B) =>
    None
