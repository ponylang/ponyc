interface _MP34First
  fun eq(a: U32): Bool
  fun first_mp34() => None

interface _MP34Second
  fun eq(a: U32): Bool
  fun second_mp34() => None

class _MP34Both
  let _n: U32
  new create(n: U32) => _n = n
  fun eq(a: U32): Bool => a == _n
  fun first_mp34() => None
  fun second_mp34() => None

class _MP34Other
  new create() => None
  fun eq(a: U32): Bool => false

trait MP34Published
  fun value(): U32

  fun matches_union(n: U32): String =>
    let x: (_MP34Both | _MP34Other) =
      if value() == 0 then _MP34Other else _MP34Both(value()) end
    match n
    | x => "yes"
    else
      "no"
    end

  fun matches_intersection(n: U32): String =>
    let x: (_MP34First & _MP34Second) = _MP34Both(value())
    match n
    | x => "yes"
    else
      "no"
    end
