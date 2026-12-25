class _TypeParams[A: Stringable val, B: Any val = U8]
  let items: Array[A] = Array[A]

  fun ref add(item: A) =>
    items.push(item)

  fun narrowed[C: A](item: C) =>
    iftype A <: String val then
      let text: A = item
    end

  fun guarded(item: A) iftype A <: String val =>
    item.size()

  fun guarded(item: A) =>
    None

  fun captures(value: (String | U8 | None), pair: ((String, U8) | None)) =>
    match value
    | let text: String => text.size()
    | let x: U8 => x.string()
    end
    match pair
    | (let first: String, let second: U8) => first.size()
    end
    let lambda = {()(value) => value }
