use @pony_exitcode[None](code: I32)

// Each function in P captures a value whose type is or has an `X!` and returns
// whether the value arrives. Main runs all of them for a type argument of each
// capability, and sets one bit of the exit code for each capability where all
// of them return true. An `X!` is a `tag` for an `iso` and a `box` for a `trn`.
// For the others it is the type argument itself.

class Inner
  let n: U64
  new create(n': U64) => n = n'

class Holder
  fun same[X: Any #any](x: X!, y: Any tag): Bool => x is y

primitive P
  fun by_name[X: Any #any](x: X!): Bool =>
    let t: Any tag = x
    {()(x, t): Bool => x is t}()

  fun typed[X: Any #any](x: X!): Bool =>
    let t: Any tag = x
    {()(y: X! = x, t): Bool => y is t}()

  fun literal[X: Any #any](x: X!): Bool =>
    let t: Any tag = x
    let a = object fun same(): Bool => x is t end
    a.same()

  fun tuple[X: Any #any](x: (X!, U64)): Bool =>
    let t: Any tag = x._1
    {()(x, t): Bool => (x._1 is t) and (x._2 == 7)}()

  fun type_argument[X: Any #any](x: Array[X!] ref, t: Any tag): Bool =>
    {()(x, t): Bool => try x(0)? is t else false end}()

  fun partial[X: Any #any](x: X!): Bool =>
    let t: Any tag = x
    let h: Holder ref = Holder
    (h~same[X](x, t))()

  fun all[X: Any #any](x: X!): Bool =>
    by_name[X](x) and typed[X](x) and literal[X](x) and tuple[X]((x, 7)) and
      type_argument[X]([as X!: x], x) and partial[X](x)

actor Main
  new create(env: Env) =>
    var code: I32 = 0
    let i: Inner iso = recover Inner(1) end
    if P.all[Inner iso](i) then code = code + 1 end
    let t: Inner trn = recover Inner(2) end
    if P.all[Inner trn](t) then code = code + 2 end
    if P.all[Inner ref](Inner(3)) then code = code + 4 end
    if P.all[Inner val](recover Inner(4) end) then code = code + 8 end
    if P.all[Inner box](Inner(5)) then code = code + 16 end
    if P.all[Inner tag](Inner(6)) then code = code + 32 end
    @pony_exitcode(code)
