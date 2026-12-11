use @pony_exitcode[None](code: I32)

// An iftype on an unconstrained type parameter, written inside a lambda or an
// object literal, narrows that parameter in the literal (#6792).

class G[A]
  fun lambda(a: A): Bool =>
    let l = {(y: A): Bool =>
      iftype A <: Stringable #read then y.string() == "1" else false end }
    l(consume a)

  fun literal(a: A): Bool =>
    let o = object
      fun apply(y: A): Bool =>
        iftype A <: Stringable #read then y.string() == "1" else false end
    end
    o(consume a)

primitive P
  fun method[A](a: A): Bool =>
    let o = object
      fun apply(y: A): Bool =>
        iftype A <: Stringable #read then y.string() == "1" else false end
    end
    o(consume a)

trait T[A]
  fun default(a: A): Bool =>
    let o = object
      fun apply(y: A): Bool =>
        iftype A <: Stringable #read then y.string() == "1" else false end
    end
    o(consume a)

class Concrete is T[U8]
class ConcreteNot is T[Env]
class Renamed[B] is T[B]
class Same[A] is T[A]

class Pair[A, B]
  fun tuple(a: A, b: B): Bool =>
    let l = {(x: A, y: B): Bool =>
      iftype (A, B) <: (Stringable #read, Stringable #read) then
        (x.string() + y.string()) == "12"
      else
        false
      end }
    l(consume a, consume b)

trait S
  fun f[X: Any val](x: X): U8 => 0
  fun f[X: Any val](x: X): U8 iftype X <: U32 val => 1

class Guarded[R]
  fun make(): S =>
    object ref is S
      fun f[X: Any val](x: X): U8 iftype R <: U32 val => 9
    end

class GuardedPair[R, Q]
  fun make(): S =>
    object ref is S
      fun f[X: Any val](x: X): U8 iftype (R, Q) <: (U32 val, U32 val) => 9
    end

class GuardedEither[R]
  fun make(): S =>
    object ref is S
      fun f[X: Any val](x: X): U8 iftype R <: U32 val or R <: U16 val => 9
    end

actor Main
  new create(env: Env) =>
    var code: I32 = 1
    if (not G[U8].lambda(1)) or G[Env].lambda(env) then code = code or 2 end
    if (not G[U8].literal(1)) or G[Env].literal(env) then code = code or 4 end
    if (not P.method[U8](1)) or P.method[Env](env) then code = code or 8 end
    if (not Concrete.default(1)) or ConcreteNot.default(env)
      or (not Renamed[U8].default(1)) or Renamed[Env].default(env)
      or (not Same[U8].default(1)) or Same[Env].default(env)
    then
      code = code or 16
    end
    if (not Pair[U8, U8].tuple(1, 2)) or Pair[U8, Env].tuple(1, env) then
      code = code or 32
    end
    if (Guarded[String].make().f[U32](1) != 1)
      or (Guarded[U32].make().f[String]("a") != 9)
    then
      code = code or 64
    end
    if (GuardedPair[U32, String].make().f[U32](1) != 1)
      or (GuardedPair[U32, U32].make().f[String]("a") != 9)
      or (GuardedEither[String].make().f[U32](1) != 1)
      or (GuardedEither[U16].make().f[String]("a") != 9)
    then
      code = code or 128
    end
    @pony_exitcode(code)
