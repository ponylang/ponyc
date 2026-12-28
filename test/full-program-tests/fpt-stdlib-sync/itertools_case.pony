use "itertools"

primitive SS04Run
  fun apply(out: _SyncOut) =>
    let words = ["a"; "b"; "c"]
    let it = Iter[String](words.values())
      .filter_map[Stringable]({(w) => if w != "b" then w else None end })
    for s in it do
      out.push("match-type-arg-denies-capture-in-dead-case-iter", s.string())
    end

    for s in Iter[Stringable].maybe(U8(7)) do
      out.push("match-type-arg-denies-capture-in-dead-case-iter", s.string())
    end
