use p = "pkg"

class IM05Both is (p.A & Stringable)
  fun foo_im05(): U8 => 7
  fun string(): String iso^ => "both".clone()

class IM05OnlyA is p.A
  fun foo_im05(): U8 => 3

class IM05G[A: p.A #read]
  fun direct(a: A): U8 =>
    iftype A <: Stringable #read then a.foo_im05() + 1 else a.foo_im05() end

  fun lambda(a: A): U8 =>
    let l = {(y: A): U8 =>
      iftype A <: Stringable #read then y.foo_im05() + 1 else y.foo_im05() end }
    l(a)

primitive IM05BothVal is (p.A & Stringable)
  fun foo_im05(): U8 => 7
  fun string(): String iso^ => "both".clone()

primitive IM05OnlyAVal is p.A
  fun foo_im05(): U8 => 3

class IM05Guarded[A: p.A val]
  fun guarded(a: A): U8 => a.foo_im05()
  fun guarded(a: A): U8 iftype A <: Stringable val => a.foo_im05() + 1

trait IM05T[A: p.A #read]
  fun in_lambda(a: A): U8 =>
    let l = {(y: A): U8 =>
      iftype A <: Stringable #read then y.foo_im05() + 1 else y.foo_im05() end }
    l(a)

  fun in_object(a: A): U8 =>
    let o =
      object
        fun apply(y: A): U8 =>
          iftype A <: Stringable #read then y.foo_im05() + 1 else y.foo_im05() end
      end
    o(a)

class IM05Provider[A: p.A #read] is IM05T[A]

primitive IM05Run
  fun apply(out: _SyncOut) =>
    var code: I32 = 1
    if (IM05G[IM05Both].direct(IM05Both) != 8) or (IM05G[IM05OnlyA].direct(IM05OnlyA) != 3) then
      code = code or 2
    end
    if (IM05G[IM05Both].lambda(IM05Both) != 8) or (IM05G[IM05OnlyA].lambda(IM05OnlyA) != 3) then
      code = code or 4
    end
    if (IM05Guarded[IM05BothVal].guarded(IM05BothVal) != 8)
      or (IM05Guarded[IM05OnlyAVal].guarded(IM05OnlyAVal) != 3)
    then
      code = code or 8
    end
    if (IM05Provider[IM05Both].in_lambda(IM05Both) != 8)
      or (IM05Provider[IM05OnlyA].in_lambda(IM05OnlyA) != 3)
      or (IM05Provider[IM05Both].in_object(IM05Both) != 8)
      or (IM05Provider[IM05OnlyA].in_object(IM05OnlyA) != 3)
    then
      code = code or 16
    end
    out.exit("iftype-constraint-named-like-parameter", code)
