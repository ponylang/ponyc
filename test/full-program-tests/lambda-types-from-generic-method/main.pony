// Lambdas with type parameters that leave out types, and get them from a method
// with type parameters of its own.

interface val Same
  fun apply[A: Any val](a: A): A

interface val Plain
  fun apply(n: U8): U8

interface val Combine[X: Any val]
  fun apply[A: Any val, B: Any val](
    a: Array[(A | None)] val,
    f: {(A): B} val,
    b: B,
    x: X)
    : (B, X)

interface val Pass
  fun apply[A: Any #any](a: A): A^

interface val Size
  fun apply[A: (U8 | U16)](a: A): U32

class Holder[A: Any val]
  let _a: A
  new create(a: A) => _a = a

  fun pair(): {[Z: Any val](Z, A): (Z, A)} val =>
    {[Z: Any val](z, a) => (z, a) }

  // The constraint of the lambda's Z allows more than the one of the method's.
  fun wider(): {[Z: Any val](Z): Z} val =>
    {[Z: Any #read](z) => z }

  fun constrained(): {[Z: A](Z): (Z | A)} val =>
    {[Z: A](z) => z }

actor Main
  new create(env: Env) =>
    let o = env.out
    let same: Same = {[B: Any val](b) => b }
    o.print(same[String]("same"))
    let result_only: Same = {[B: Any val](b: B) => b }
    o.print(result_only[String]("result"))
    let parameter_only: Same = {[B: Any val](b): B => b }
    o.print(parameter_only[String]("parameter"))

    let combine: Combine[U8] = {[P: Any val, Q: Any val](a, f, b, x) =>
      try
        match a(0)?
        | let p: P => (f(p), x)
        else (b, x)
        end
      else (b, x)
      end }
    let text = {(n: U16): String => n.string() }
    let full: Array[(U16 | None)] val = [as (U16 | None): 300]
    let empty: Array[(U16 | None)] val = [as (U16 | None): None]
    (let s, let n) = combine[U16, String](full, text, "none", 1)
    (let s', let n') = combine[U16, String](empty, text, "none", 2)
    o.print(s + " " + n.string() + " " + s' + " " + n'.string())

    let pass: Pass = {[B: Any #any](b) => consume b }
    o.print(pass[String iso](recover String.>append("iso") end))

    let size: Size = {[B: (U8 | U16)](b) =>
      iftype B <: U8 then 8 else 16 end }
    o.print(size[U8](1).string() + " " + size[U16](1).string())

    // Only Plain fits a lambda without type parameters.
    let either: (Same | Plain) = {(b) => b + 1 }
    match either
    | let p: Plain => o.print(p(5).string())
    | let g: Same => o.print("generic")
    end

    let holder = Holder[U8](3)
    (let z, let a) = holder.pair()[String]("pair", 4)
    o.print(z + " " + a.string())
    o.print(holder.wider()[String]("wider"))
    match holder.constrained()[U8](9)
    | let u: U8 => o.print(u.string())
    end
