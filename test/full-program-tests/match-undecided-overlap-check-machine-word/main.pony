// Grow's method returns Grow with ever larger type arguments, so the check of
// whether a U8 is a Grow[U8] stops before it decides. The match compares an
// unboxed U8 with the pattern at compile time, so an undecided check would
// make the case never match.
class W[X]

interface Grow[A]
  fun min(y: U8): Grow[W[A]] box

actor Main
  new create(env: Env) =>
    let x: U8 = 3

    match x
    | let g: Grow[U8] box => env.out.print("Grow")
    else
      env.out.print("else")
    end
