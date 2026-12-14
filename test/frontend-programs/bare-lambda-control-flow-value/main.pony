// Each control-flow value has bare lambda branches with one signature, so it
// has the bare lambda type of that signature. Only `pick` gives the value a
// declared type.

primitive P
  fun pick(n: USize): @{(U32): U32} =>
    match n
    | 0 => @{(x: U32): U32 => x + 1}
    | 1 => @{(x: U32): U32 => x + 2}
    else
      @{(x: U32): U32 => x + 3}
    end

  fun looped(n: USize): U32 =>
    var i: USize = 0
    let f =
      while i < n do
        i = i + 1
        if i == 2 then
          @{(x: U32): U32 => x * 2}
        else
          @{(x: U32): U32 => x * 3}
        end
      else
        @{(x: U32): U32 => x}
      end
    f(10)

  fun tried(fail: Bool): U32 =>
    (try
      if fail then error end
      @{(x: U32): U32 => x + 10}
    else
      @{(x: U32): U32 => x + 20}
    end)(1)

actor Main
  new create(env: Env) =>
    let two = env.args.size() + 1
    let direct =
      (if two == 2 then
        @{(x: U32): U32 => x + 1}
      else
        @{(x: U32): U32 => x + 2}
      end)(5)
    env.out.print(direct.string())

    let held = @{(x: U32): U32 => x + 100}
    let f = if two == 2 then held else @{(x: U32): U32 => x + 200} end
    env.out.print(f(5).string())
    let g = if two == 3 then held else @{(x: U32): U32 => x + 200} end
    env.out.print(g(5).string())

    env.out.print(P.pick(0)(5).string())
    env.out.print(P.pick(1)(5).string())
    env.out.print(P.pick(2)(5).string())
    env.out.print(P.looped(0).string())
    env.out.print(P.looped(1).string())
    env.out.print(P.looped(2).string())
    env.out.print(P.tried(false).string())
    env.out.print(P.tried(true).string())
