interface Runner
  fun apply(): U8

trait W
  fun w(): U8 => 7

trait T
  fun v(): (U8 | String)

  fun mk(): Runner val =>
    let x = v()
    object val is (Runner & W)
      fun apply(): U8 =>
        match x
        | let u: U8 => u
        else
          0
        end
    end

class C is T
  new create() => None
  fun v(): U8 => 1

trait G[A: Any val]
  fun g(x: (U8 | String)): U8 => 0
  fun g(x: (U8 | String)): U8 iftype A <: U8 val =>
    match x
    | let u: U8 => u
    else
      0
    end

class D[B: Any val] is G[B]
  new create() => None

trait A0
  fun a(x: U8 = 1): U8

trait A1 is A0

trait B0
  fun b(x: U8 = 1): U8 => x

trait B1
  fun b(x: U8 = 1): U8 => x + 1

trait B2 is (B0 & B1)

actor Main
  new create(env: Env) =>
    env.out.print(C.mk()().string())
    env.out.print(D[U8].g(U8(3)).string())
