// As match-inherited-value-pattern, for tuples: a value pattern that takes a
// tuple, and value patterns inside a tuple pattern. The parameter of the
// class's eq has another layout than the parameter of the trait's.

trait TakesTuple
  fun matches(x: ((U8, U16) | (U16, U8) | U8)): Bool =>
    match x
    | this => true
    else
      false
    end

  fun matches_whole(x: (U8, U16)): Bool =>
    match x
    | this => true
    else
      false
    end

  fun eq(that: (U8, U16)): Bool

class Boxed is TakesTuple
  new create() => None
  fun eq(that: ((U8 | None), (U16 | None))): Bool =>
    match that
    | (let a: U8, let b: U16) => (a == 1) and (b == 2)
    else
      false
    end

class Either is TakesTuple
  new create() => None
  fun eq(that: ((U8, U16) | (U16, U8))): Bool =>
    match that
    | (let a: U8, let b: U16) => (a == 1) and (b == 2)
    else
      true
    end

class Anything is TakesTuple
  new create() => None
  fun eq(that: Any box): Bool => true

trait InTuple
  fun matches(x: (((U8 | U16), ((U8 | U16), String)) | None)): Bool =>
    match x
    | (this, (this, "x")) => true
    else
      false
    end

  fun eq(that: U8): Bool

class Wider is InTuple
  new create() => None
  fun eq(that: (U8 | U16)): Bool =>
    match that
    | let a: U8 => a == 3
    | let b: U16 => true
    end

actor Main
  new create(env: Env) =>
    for t in [as TakesTuple: Boxed; Either; Anything].values() do
      if not t.matches((U8(1), U16(2))) then env.exitcode(1) end
      if t.matches((U16(1), U8(2))) then env.exitcode(2) end
      if t.matches(U8(1)) then env.exitcode(3) end
      if not t.matches_whole((1, 2)) then env.exitcode(4) end
    end

    if Boxed.matches((U8(1), U16(3))) then env.exitcode(5) end

    let w = Wider
    if not w.matches((U8(3), (U8(3), "x"))) then env.exitcode(6) end
    if w.matches((U8(3), (U8(4), "x"))) then env.exitcode(7) end
    if w.matches((U8(3), (U16(3), "x"))) then env.exitcode(8) end
    if w.matches((U16(3), (U8(3), "x"))) then env.exitcode(9) end
    if w.matches((U8(3), (U8(3), "y"))) then env.exitcode(10) end
    if w.matches(None) then env.exitcode(11) end
