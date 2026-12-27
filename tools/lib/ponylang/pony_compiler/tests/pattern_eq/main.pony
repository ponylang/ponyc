primitive P
  fun f(a: U8, x: U8): Bool =>
    match a
    | x => true
    else
      false
    end

actor Main
  new create(env: Env) => None
