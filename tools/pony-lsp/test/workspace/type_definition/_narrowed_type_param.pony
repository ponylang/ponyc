class _TypeDefNarrowed[A: Stringable val]
  fun f(item: A) =>
    iftype A <: String val then
      let text: A = item
    end
