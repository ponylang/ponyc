primitive Show
  fun apply(x: Any val): String =>
    match x
    | let y: U8 => "U8 " + y.string()
    | let y: U16 => "U16 " + y.string()
    | let y: String => y
    else
      "none"
    end

interface A1
  fun val m(x: U8): String
  fun box one() => None

interface B1
  fun ref m(x: String): String
  fun box two() => None

// The receiver can't call the method of A1, and it takes another type.
primitive P1
  fun first(x: ((A1 ref & B1 ref) | D ref)): String => x.m("a")
  fun last(x: (D ref | (B1 ref & A1 ref))): String => x.m("a")

interface A2
  fun val m(x: U8): (String | None)
  fun box one() => None

interface B2
  fun ref m(x: (U8 | None)): String
  fun box two() => None

// The method that can be called takes more than the first one.
primitive P2
  fun first(x: ((A2 ref & B2 ref) | D ref)): String => x.m(None)
  fun last(x: (D ref | (B2 ref & A2 ref))): String => x.m(None)

interface A3
  fun val m(x: U8): String
  fun box one() => None

interface B3
  fun ref m(x: String): String ?
  fun box two() => None

// Only the method that can be called is partial.
primitive P3
  fun first(x: ((A3 ref & B3 ref) | D ref)): String =>
    try x.m("a")? else "error" end

  fun last(x: (D ref | (B3 ref & A3 ref))): String =>
    try x.m("a")? else "error" end

interface A4
  fun val m(x: U8): String ?
  fun box one() => None

interface B4
  fun ref m(x: String): String
  fun box two() => None

// Only the method that can't be called is partial.
primitive P4
  fun first(x: ((A4 ref & B4 ref) | D ref)): String => x.m("a")
  fun last(x: (D ref | (B4 ref & A4 ref))): String => x.m("a")

interface A5
  fun ref m(x: U8): String
  fun box one() => None

interface B5
  fun ref m(x: String): String
  fun box two() => None

// The receiver can call both, and they take different types.
primitive P5
  fun first(x: ((A5 ref & B5 ref) | D ref)): String => x.m(3)

class C
  new create() => None
  fun box m(x: (U8 | String | None)): String => Show(x)
  fun box one() => None
  fun box two() => None

class D
  new create() => None
  fun box m(x: (U8 | String | None)): String => Show(x)

interface A6
  fun ref m(x: U8): U8 ?
  fun box one() => None

interface B6
  fun ref m(x: U8): U8
  fun box two() => None

class C6
  new create() => None
  fun ref m(x: U8): U8 => x
  fun box one() => None
  fun box two() => None

class D6
  new create() => None
  fun ref m(x: U8): U8 ? => if x == 9 then error else x + 1 end

// D6 can raise an error, and one member of the intersection can too.
primitive P6
  fun f(x: ((A6 ref & B6 ref) | D6 ref)): String =>
    try x.m(9)?.string() else "error" end

interface A7
  fun ref m(): (U8 | None)
  fun box one() => None

interface B7
  fun ref m(): (U8 | String)
  fun box two() => None

class C7
  new create() => None
  fun ref m(): U8 => 3
  fun box one() => None
  fun box two() => None

class D7
  new create() => None
  fun ref m(): (U8 | None) => None

// D7 returns a value that only one member of the intersection can.
primitive P7
  fun f(x: ((A7 ref & B7 ref) | D7 ref)): String =>
    match x.m() | let y: U8 => y.string() | None => "none" end

interface A8
  fun val m(x: U8): String
  fun box one() => None

interface B8
  fun ref m(x: String): String
  fun box two() => None

class C8
  new create() => None
  fun box m(x: (U8 | String)): String => "C8"
  fun box one() => None
  fun box two() => None

class D8
  new create() => None
  fun box m(x: String): String => "D8"

// The parameter of D8 is narrower than the combined one.
primitive P8
  fun f(x: ((A8 ref & B8 ref) | D8 ref)): String => x.m("a")

actor Main
  new create(env: Env) =>
    env.out.print("P1.first(C): " + P1.first(C))
    env.out.print("P1.first(D): " + P1.first(D))
    env.out.print("P1.last(C): " + P1.last(C))
    env.out.print("P1.last(D): " + P1.last(D))
    env.out.print("P2.first(C): " + P2.first(C))
    env.out.print("P2.first(D): " + P2.first(D))
    env.out.print("P2.last(C): " + P2.last(C))
    env.out.print("P2.last(D): " + P2.last(D))
    env.out.print("P3.first(C): " + P3.first(C))
    env.out.print("P3.first(D): " + P3.first(D))
    env.out.print("P3.last(C): " + P3.last(C))
    env.out.print("P3.last(D): " + P3.last(D))
    env.out.print("P4.first(C): " + P4.first(C))
    env.out.print("P4.first(D): " + P4.first(D))
    env.out.print("P4.last(C): " + P4.last(C))
    env.out.print("P4.last(D): " + P4.last(D))
    env.out.print("P5.first(C): " + P5.first(C))
    env.out.print("P5.first(D): " + P5.first(D))
    env.out.print("P6.f(C6): " + P6.f(C6))
    env.out.print("P6.f(D6): " + P6.f(D6))
    env.out.print("P7.f(C7): " + P7.f(C7))
    env.out.print("P7.f(D7): " + P7.f(D7))
    env.out.print("P8.f(C8): " + P8.f(C8))
    env.out.print("P8.f(D8): " + P8.f(D8))
