use @pony_exitcode[None](code: I32)
use p = "pkg"

// A type parameter whose constraint is a type from another package with the
// parameter's name, such as `A: p.A`, keeps that constraint when an iftype
// narrows it (#6805).

class Both is (p.A & Stringable)
  fun foo(): U8 => 7
  fun string(): String iso^ => "both".clone()

class OnlyA is p.A
  fun foo(): U8 => 3

class G[A: p.A #read]
  fun direct(a: A): U8 =>
    iftype A <: Stringable #read then a.foo() + 1 else a.foo() end

  fun lambda(a: A): U8 =>
    let l = {(y: A): U8 =>
      iftype A <: Stringable #read then y.foo() + 1 else y.foo() end }
    l(a)

primitive BothVal is (p.A & Stringable)
  fun foo(): U8 => 7
  fun string(): String iso^ => "both".clone()

primitive OnlyAVal is p.A
  fun foo(): U8 => 3

class Guarded[A: p.A val]
  fun guarded(a: A): U8 => a.foo()
  fun guarded(a: A): U8 iftype A <: Stringable val => a.foo() + 1

trait T[A: p.A #read]
  fun in_lambda(a: A): U8 =>
    let l = {(y: A): U8 =>
      iftype A <: Stringable #read then y.foo() + 1 else y.foo() end }
    l(a)

  fun in_object(a: A): U8 =>
    let o =
      object
        fun apply(y: A): U8 =>
          iftype A <: Stringable #read then y.foo() + 1 else y.foo() end
      end
    o(a)

class Provider[A: p.A #read] is T[A]

actor Main
  new create(env: Env) =>
    var code: I32 = 1
    if (G[Both].direct(Both) != 8) or (G[OnlyA].direct(OnlyA) != 3) then
      code = code or 2
    end
    if (G[Both].lambda(Both) != 8) or (G[OnlyA].lambda(OnlyA) != 3) then
      code = code or 4
    end
    if (Guarded[BothVal].guarded(BothVal) != 8)
      or (Guarded[OnlyAVal].guarded(OnlyAVal) != 3)
    then
      code = code or 8
    end
    if (Provider[Both].in_lambda(Both) != 8)
      or (Provider[OnlyA].in_lambda(OnlyA) != 3)
      or (Provider[Both].in_object(Both) != 8)
      or (Provider[OnlyA].in_object(OnlyA) != 3)
    then
      code = code or 16
    end
    @pony_exitcode(code)
