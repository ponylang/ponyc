// The members of the intersection have eq methods with equivalent struct types
// for the parameter, and no type combines those. A match runs the eq method of
// the object.
interface val W
  fun area(width: U32, height: U32): U32

interface val H
  fun area(height: U32, width: U32): U32

struct S[X: Any val]
  let n: U32
  new create(n': U32) => n = n'

interface EqW
  fun box eq(that: S[W] box): Bool
  fun w()

interface EqH
  fun box eq(that: S[H] box): Bool
  fun h()

class Same
  let _n: U32
  new create(n: U32) => _n = n
  fun box eq(that: S[W] box): Bool => _n == that.n
  fun w() => None
  fun h() => None

class Next
  let _n: U32
  new create(n: U32) => _n = n
  fun box eq(that: S[H] box): Bool => (_n + 1) == that.n
  fun w() => None
  fun h() => None

actor Main
  new create(env: Env) =>
    for p in [as (EqW & EqH): Same(5); Same(6); Next(4); Next(5)].values() do
      env.out.print(by_w(p, S[W](5)) + " " + by_h(p, S[H](5)))
    end

  fun by_w(p: (EqW & EqH), x: S[W]): String =>
    match x
    | p => "equal"
    else "different"
    end

  fun by_h(p: (EqH & EqW), x: S[H]): String =>
    match x
    | p => "equal"
    else "different"
    end
