// It takes 6 steps to find that a Three is a Two. The type checker stops before
// that, so for the value pattern it uses the eq method of the first interface,
// which takes a Three. An Other isn't a Three, so eq must not get it. The program
// can't read an Other tag.

primitive P1
primitive P2
primitive P3

interface Two[X, Y]
  fun f(): (Two[Y, X] | None)
  fun get(): U32

class Three[A, B, C]
  fun f(): (Three[B, C, A] | None) => None
  fun get(): U32 => 1

class Other
  var n: U32 = 42
  fun f(): None => None
  fun get(): U32 => n

interface EqThree
  fun eq(that: Three[P1, P2, P3] box): Bool

interface EqTwo
  fun eq(that: Two[P1, P2] box): Bool

class Pattern
  let _env: Env
  new create(env: Env) => _env = env

  fun eq(that: Any box): Bool =>
    match that
    | let t: Three[P1, P2, P3] box => _env.out.print("eq gets a Three")
    else
      _env.out.print("eq gets an Other")
    end
    true

primitive Try
  fun apply(x: (Three[P1, P2, P3] box | Other tag),
    p: (EqThree box & EqTwo box)): String
  =>
    match x
    | p => "equal"
    else
      "not equal"
    end

actor Main
  new create(env: Env) =>
    let o: Other tag = Other
    env.out.print(Try(o, Pattern(env)))
    env.out.print(Try(Three[P1, P2, P3], Pattern(env)))
