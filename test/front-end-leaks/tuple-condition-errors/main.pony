actor Main
  new create(env: Env) => None

  fun f[A: Any val](a: A) =>
    iftype A <: ((U8, Any val) & (Any val, U8)) then
      a._3
      (let x, let y, let z) = a
    end
    iftype A <: ((U8, Any val) | None) then
      a._1
    end
