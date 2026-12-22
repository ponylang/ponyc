type Pair is ((U8 | None), String)

interface I1
  fun val alias(): ((U8, String) | None)
  fun val generic[A: U8 val](x: A): U8
  fun tag view(x: U8): Any tag
  fun box one() => None

interface I2
  fun ref alias(): Pair
  fun ref generic[A: Any val](x: A): Any val
  fun box view(x: this->U8): None
  fun box two() => None

class C
  new create() => None
  fun box alias(): (U8, String) => (7, "seven")
  fun box generic[A: Any val](x: A): A => x
  fun tag view(x: U8): None => None
  fun box one() => None
  fun box two() => None

interface A11
  fun ref m(x: U8): (U8 | None) ?
  fun box one() => None

interface B11
  fun ref m(x: U8): (U8 | String) ?
  fun box two() => None

class C11
  new create() => None
  fun ref m(x: U8): U8 ? => if x == 0 then error else x end
  fun box one() => None
  fun box two() => None

class D11
  new create() => None
  fun ref m(x: U8): U8 => x
  fun box one() => None
  fun box two() => None

// Every member's method is partial, so the call is.
primitive P11
  fun f(x: (A11 ref & B11 ref), n: U8): String =>
    try
      match x.m(n)? | let y: U8 => y.string() | None => "none" end
    else "error" end

interface A12
  fun ref m(): (U8 | U16 | None)
  fun box one() => None

interface B12
  fun ref m(): (U8 | U16 | String)
  fun box two() => None

class C12
  new create() => None
  fun ref m(): U16 => 700
  fun box one() => None
  fun box two() => None

// The result is a union in both members.
primitive P12
  fun p(x: (A12 ref & B12 ref)): String =>
    match x.m() | let a: U16 => a.string() else "no" end
  fun q(x: (B12 ref & A12 ref)): String =>
    match x.m() | let a: U16 => a.string() else "no" end

interface A13
  fun ref m(): ((U8, (String | None)) | (U8, U8, U8))
  fun box one() => None

interface B13
  fun ref m(): ((U8 | None), String)
  fun box two() => None

class C13
  new create() => None
  fun ref m(): (U8, String) => (7, "x")
  fun box one() => None
  fun box two() => None

// The result is a tuple in a union with a tuple of another size.
primitive P13
  fun p(x: (A13 ref & B13 ref)): String =>
    match x.m() | (let a: U8, _) => a.string() else "no" end
  fun q(x: (B13 ref & A13 ref)): String =>
    (let a, let b) = x.m(); a.string() + b

interface A14
  fun ref m(): (((U8 | None), String) | (String, String))
  fun box one() => None

interface B14
  fun ref m(): (U8, (String | None))
  fun box two() => None

class C14
  new create() => None
  fun ref m(): (U8, String) => (7, "x")
  fun box one() => None
  fun box two() => None

// Each element of the tuple is narrower in the other member.
primitive P14
  fun p(x: (A14 ref & B14 ref)): String =>
    match x.m() | (let a: U8, _) => a.string() else "no" end
  fun q(x: (B14 ref & A14 ref)): String =>
    (let a, let b) = x.m(); a.string() + b.string()

class R15
  new iso create() => None

interface A15
  fun ref m(): ((R15 ref, U8) | U8)
  fun box one() => None

interface B15
  fun ref m(): ((R15 val, U8) | U8)
  fun box two() => None

class C15
  new create() => None
  fun ref m(): (R15 iso^, U8) => (R15, 4)
  fun box one() => None
  fun box two() => None

// The elements differ only in capability.
primitive P15
  fun p(x: (A15 ref & B15 ref)): String =>
    match x.m() | (_, let a: U8) => a.string() | let u: U8 => "no" end

interface J116
  fun box j1(): U8

interface J216
  fun box j2(): U8

class K16
  new val create() => None
  fun box j1(): U8 => 5
  fun box j2(): U8 => 6

interface A16
  fun ref m(): (J116 val | U8)
  fun box one() => None

interface B16
  fun ref m(): (J216 val | U8)
  fun box two() => None

class C16
  new create() => None
  fun ref m(): K16 val => K16
  fun box one() => None
  fun box two() => None

// The result types aren't related.
primitive P16
  fun p(x: (A16 ref & B16 ref)): String =>
    match x.m() | let a: J116 val => a.j1().string() | let u: U8 => "no" end
  fun q(x: (B16 ref & A16 ref)): String =>
    match x.m() | let a: J216 val => a.j2().string() | let u: U8 => "no" end

actor Main
  new create(env: Env) =>
    first(C, env.out)
    last(C, env.out)
    env.out.print("P11.f(C11, 0): " + P11.f(C11, 0))
    env.out.print("P11.f(C11, 4): " + P11.f(C11, 4))
    env.out.print("P11.f(D11, 0): " + P11.f(D11, 0))
    env.out.print("P12.p(C12): " + P12.p(C12))
    env.out.print("P12.q(C12): " + P12.q(C12))
    env.out.print("P13.p(C13): " + P13.p(C13))
    env.out.print("P13.q(C13): " + P13.q(C13))
    env.out.print("P14.p(C14): " + P14.p(C14))
    env.out.print("P14.q(C14): " + P14.q(C14))
    env.out.print("P15.p(C15): " + P15.p(C15))
    env.out.print("P16.p(C16): " + P16.p(C16))
    env.out.print("P16.q(C16): " + P16.q(C16))

  fun first(x: (I1 ref & I2 ref), out: OutStream) =>
    (let a, let b) = x.alias()
    out.print(a.string() + " " + b)
    match x.generic[String]("generic")
    | let s: String => out.print(s)
    end
    x.view(1)
    out.print("view")

  fun last(x: (I2 ref & I1 ref), out: OutStream) =>
    (let a, let b) = x.alias()
    out.print(a.string() + " " + b)
    match x.generic[String]("generic")
    | let s: String => out.print(s)
    end
    x.view(1)
    out.print("view")
