interface _First
  fun eq(a: U32): Bool
  fun first() => None

interface _Second
  fun eq(a: U32): Bool
  fun second() => None

class _Both
  let _n: U32
  new create(n: U32) => _n = n
  fun eq(a: U32): Bool => a == _n
  fun first() => None
  fun second() => None

class _Other
  new create() => None
  fun eq(a: U32): Bool => false

trait Published
  fun value(): U32

  fun matches_union(n: U32): String =>
    let x: (_Both | _Other) =
      if value() == 0 then _Other else _Both(value()) end
    match n
    | x => "yes"
    else
      "no"
    end

  fun matches_intersection(n: U32): String =>
    let x: (_First & _Second) = _Both(value())
    match n
    | x => "yes"
    else
      "no"
    end
