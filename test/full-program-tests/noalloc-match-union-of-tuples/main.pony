// A \noalloc\ method can match a value as a union of tuples. The match copies
// the value to a box only if the program has a tuple type that can match one of
// those tuples and isn't a subtype of the union. This program has another tuple
// type, but it can't match.

type Pair is ((U64, Bool) | (String, Bool))

primitive AsPair
  fun \noalloc\ apply(t: Any val): (Pair | None) =>
    match t
    | let p: Pair => p
    end

// An (Any val, U8) can match this type element by element, and that copies it
// to a box. The method can still be \noalloc\ if the box doesn't leave it.
type Item is ((ItemKey, U8) | None)

class val ItemKey
  new val create() => None

class val IsItem
  new val create() => None
  fun \noalloc\ eq(that: Item): Bool => that isnt None

primitive ReadItem
  fun \noalloc\ captured(x: Any val): U8 =>
    match x
    | let item: Item => match item | (_, let n: U8) => n else 0 end
    else
      1
    end

  fun \noalloc\ compared(x: Any val, is_item: IsItem): Bool =>
    match x
    | is_item => true
    else
      false
    end

actor Main
  new create(env: Env) =>
    let other: (U8, Bool) = (7, true)
    let pair: Pair = (U64(8), true)
    for x in [as Any val: other; pair].values() do
      match AsPair(x)
      | (let n: U64, _) => env.out.print(n.string())
      else
        env.out.print("else")
      end
    end

    let same_layout: (ItemKey, U8) = (ItemKey, 5)
    let other_layout: (Any val, U8) = (ItemKey, 6)
    for x in [as Any val: same_layout; other_layout; None].values() do
      env.out.print(ReadItem.captured(x).string() + " " +
        ReadItem.compared(x, IsItem).string())
    end
