trait _HintAppliedTo[A: Any val]
  fun box own(): A
  fun box applied(
    x: U32 val,
    y: (A | None val) = (let z: (A | None val) = None; z))
    : U32 val
  =>
    x

class _HintApplies is _HintAppliedTo[U32]
  new create() => None
  fun box own(): U32 val => 1

class _HintNarrows[U: Any val]
  fun box narrow(y: U): None val =>
    iftype U <: U8 then
      let o =
        object ref
          let k: U = y
          fun box same(q: U): U =>
            let r: U = q
            r
        end
      let f = {(p: U): U => let k: U = p; k }
      let g = {()(q: U = y): None val => None }
    end

  fun box apply_some(): None val =>
    let h = _HintApplies~applied()

  fun box narrow_alias(y: U): None val =>
    iftype U <: _HintSmall then
      let i = {()(q: U = y): None val => None }
      // An unsigned U8.
      None
    end

  fun box narrow_later(y: U): None val =>
    iftype U <: _HintLater then
      let j = {()(q: U = y, r: String = ""): None val => None }
      None
    end

type _HintLater is U8
