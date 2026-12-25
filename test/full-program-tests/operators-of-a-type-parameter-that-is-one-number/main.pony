// In each iftype, a call on `a` has two methods: one from the constraint, with
// A in its signature, and one from the number, with that number. If one returns
// an A and the other returns the number, the result is an A that can also be
// used as the number.

primitive Double
  fun apply[A: (Real[A] val & Number)](a: A): A =>
    iftype A <: F64 then a + a
    elseif A <: U8 then
      let b: U8 = (a * 2) + 0
      b
    else a end

primitive Halves
  fun apply[A: (Integer[A] val & Unsigned)](a: A): (A, A) =>
    iftype A <: U8 then a.divrem(2) else (a, a) end

primitive Smaller
  fun apply[A: Real[A] val](a: A, b: A): A =>
    iftype A <: I32 then
      if (a < b) and (a != b) then -b else a.min(b) end
    else a end

actor Main
  new create(env: Env) =>
    env.out.print(Double[F64](1.5).string())
    env.out.print(Double[U8](4).string())
    env.out.print(Double[U16](4).string())
    (let half, let rest) = Halves[U8](7)
    env.out.print(half.string() + " " + rest.string())
    env.out.print(Smaller[I32](1, 2).string())
    env.out.print(Smaller[I64](1, 2).string())
