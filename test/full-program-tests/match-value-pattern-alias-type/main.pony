// A value pattern whose type is an alias of a number or Bool matches the same
// values as a pattern of the type the alias names.
type MyI is I32
type MyB is Bool
type MyF is F64

primitive Patterns
  fun signed(): MyI => -3
  fun yes(): MyB => true
  fun half(): MyF => 0.5

actor Main
  new create(env: Env) =>
    env.out.print(check(-3) + " " + check(3))
    let b: MyB = false
    env.out.print(
      match b
      | Patterns.yes() => "yes"
      else "no"
      end)
    let f: MyF = 0.5
    env.out.print(
      match f
      | Patterns.half() => "half"
      else "other"
      end)

  fun check(x: MyI): String =>
    match x
    | Patterns.signed() => "minus three"
    else "other"
    end
