// The methods of T have `iftype` specializations. Methods that override them,
// or that a type gets from T, have literals with names and scopes of their own.
trait T[A: Any val]
  fun box f(x: U8 = 0): U8 => 0

  fun box f(x: U8 = 0): U8 iftype A <: U8 =>
    {(): U8 => var i: U8 = 0; while i < x do i = i + 1 end; i}()

  fun box g(): U8 =>
    try error else {(): U8 => let r: U8 = 4; r}() end

  fun box g(): U8 iftype A <: U16 =>
    object fun h(): U8 => let q: U8 = 9; q end.h()

class Default is T[String]
  fun box f(
    x: U8 = object
      let z: U8 = {(): U8 => 3}()
      fun h(): U8 => z
    end.h())
    : U8
  =>
    x

class Loops is T[String]
  fun box f(x: U8 = 0): U8 =>
    let o =
      object
        var n: U8 = 1
        fun ref go(): U8 =>
          for i in [as U8: 1; 2].values() do n = n + i end
          match n
          | let m: U8 if m > 3 => m
          else
            0
          end
      end
    let nested =
      {(k: U8): U8 =>
        {(): U8 =>
          let j = k
          try if j > 0 then error end; 0 else j end
        }()
      }
    o.go() + nested(x)

class Specialized[B: Any val] is T[B]
  fun box f(x: U8 = 0): U8 iftype B <: U8 =>
    {(): U8 => let t: U8 = 40; t + x}()

class Bare is T[U8]
  fun box f(x: U8 = 0): U8 =>
    (@{(y: U8): U8 => let z = y; z})(x)

class Inherits is T[U16]

actor Main
  new create(env: Env) =>
    let out = env.out
    out.print("default " + Default.f().string())
    out.print("loops " + Loops.f(5).string())
    out.print("specialized " + Specialized[U8].f(2).string())
    out.print("unguarded " + Specialized[String].f(2).string())
    out.print("bare " + Bare.f(6).string())
    out.print("inherits " + Inherits.f(3).string())
    out.print("g " + Loops.g().string() + " " + Inherits.g().string())
