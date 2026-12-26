use @pony_exitcode[None](code: I32)

// C inherits a guard from Base that names A40, and each alias below A40 uses
// the next one twice. The check of the guard must not do twice the work with
// each level. `Both` has the type of the guard, `One` hasn't.

trait T1
  fun n(): I32

trait T2

class val One is T1
  fun n(): I32 => 1

class val Both is (T1 & T2)
  fun n(): I32 => 2

type A0 is (T1 val & T2 val)
type A1 is (A0 & A0)
type A2 is (A1 & A1)
type A3 is (A2 & A2)
type A4 is (A3 & A3)
type A5 is (A4 & A4)
type A6 is (A5 & A5)
type A7 is (A6 & A6)
type A8 is (A7 & A7)
type A9 is (A8 & A8)
type A10 is (A9 & A9)
type A11 is (A10 & A10)
type A12 is (A11 & A11)
type A13 is (A12 & A12)
type A14 is (A13 & A13)
type A15 is (A14 & A14)
type A16 is (A15 & A15)
type A17 is (A16 & A16)
type A18 is (A17 & A17)
type A19 is (A18 & A18)
type A20 is (A19 & A19)
type A21 is (A20 & A20)
type A22 is (A21 & A21)
type A23 is (A22 & A22)
type A24 is (A23 & A23)
type A25 is (A24 & A24)
type A26 is (A25 & A25)
type A27 is (A26 & A26)
type A28 is (A27 & A27)
type A29 is (A28 & A28)
type A30 is (A29 & A29)
type A31 is (A30 & A30)
type A32 is (A31 & A31)
type A33 is (A32 & A32)
type A34 is (A33 & A33)
type A35 is (A34 & A34)
type A36 is (A35 & A35)
type A37 is (A36 & A36)
type A38 is (A37 & A37)
type A39 is (A38 & A38)
type A40 is (A39 & A39)

trait Base
  fun f[A: T1 val](x: A): I32 => x.n()
  fun f[A: T1 val](x: A): I32 iftype A <: A40 => x.n() * 10

class C is Base

actor Main
  new create(env: Env) =>
    let c = C
    @pony_exitcode(c.f[One](One) + c.f[Both](Both))
