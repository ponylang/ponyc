use @pony_exitcode[None](code: I32)
use @printf[I32](fmt: Pointer[U8] tag, ...)

interface A1
  fun val m(x: U8): U8
  fun box one() => None

interface B1
  fun ref m(x: U8, y: U8): U8
  fun box two() => None

primitive P1
  fun get(): (A1 iso^ & B1 iso^) ? => error
  fun apply(x: (A1 ref & B1 ref)) => let r = x.m(1, 2)

interface A2
  fun ref m(x: U8, y: U8): U8
  fun box one() => None

interface B2
  fun val m(x: U8): U8
  fun box two() => None

primitive P2
  fun get(): (A2 iso^ & B2 iso^) ? => error
  fun apply(x: (A2 ref & B2 ref)) => let r = x.m(1, 2)

interface A3
  fun val m[A: Any val](x: A): A
  fun box one() => None

interface B3
  fun ref m(x: U8): U8
  fun box two() => None

primitive P3
  fun get(): (A3 iso^ & B3 iso^) ? => error
  fun apply(x: (A3 ref & B3 ref)) => let r = x.m(1)

interface A4
  fun val m(): String
  fun box one() => None

interface B4
  fun ref m(): U8
  fun box two() => None

primitive P4
  fun get(): (A4 iso^ & B4 iso^) ? => error
  fun apply(x: (A4 ref & B4 ref)) => let r = x.m()

interface A5
  fun val m(): U8
  fun box one() => None

interface B5
  fun ref m(): (U8, U8)
  fun box two() => None

primitive P5
  fun get(): (A5 iso^ & B5 iso^) ? => error
  fun apply(x: (A5 ref & B5 ref)) => let r = x.m()

interface A6
  fun val m(): (U8, U8)
  fun box one() => None

interface B6
  fun ref m(): (U8, U8, U8)
  fun box two() => None

primitive P6
  fun get(): (A6 iso^ & B6 iso^) ? => error
  fun apply(x: (A6 ref & B6 ref)) => let r = x.m()

interface A7
  fun val m(): (U8, U8, U8)
  fun box one() => None

interface B7
  fun ref m(): (U16, String)
  fun box two() => None

primitive P7
  fun get(): (A7 iso^ & B7 iso^) ? => error
  fun apply(x: (A7 ref & B7 ref)) => let r = x.m()

interface A8
  fun val eq(x: U8): String
  fun box one() => None

interface B8
  fun box eq(x: U8): Bool
  fun box two() => None

primitive P8
  fun get(): (A8 iso^ & B8 iso^) ? => error

  fun apply(x: (A8 box & B8 box)): Bool =>
    match U8(1)
    | x => true
    else
      false
    end

interface A9
  fun ref m[X: Any val](x: X): U8
  fun box one() => None

interface B9
  fun ref m[X: String](x: X): (U8, U8)
  fun box two() => None

primitive P9
  fun get(): (A9 ref & B9 ref) ? => error
  fun f(x: (A9 ref & B9 ref)) => x.m[U8](1)
  fun g(x: (B9 ref & A9 ref)) => x.m[U8](1)

interface A10
  fun ref m(x: U8, y: U8): U8
  fun box one() => None

interface B10
  fun val m(x: U8): U8
  fun box two() => None

// The arguments come before the receiver, and x and y print when they are
// evaluated.
primitive P10
  fun get(): (A10 ref & B10 ref) ? => error

  fun arg(out: OutStream, s: String): U8 =>
    out.print("10 " + s)
    1

  fun positional(out: OutStream) =>
    try
      get()?.m(arg(out, "x"), arg(out, "y"))
    else
      out.print("10 positional")
    end

  fun named(out: OutStream) =>
    try
      get()?.m(where y = arg(out, "y"), x = arg(out, "x"))
    else
      out.print("10 named")
    end

interface B11
  fun val add(x: U8): String
  fun box two() => None

interface A11
  fun ref add(x: U8): U8

// The receiver of an operator comes before its argument.
primitive P11
  fun get(): (A11 ref & B11 ref) ? => error

  fun arg(): U8 =>
    @pony_exitcode(1)
    1

// A default argument that must not be evaluated.
primitive Fail
  fun apply(): U8 =>
    @pony_exitcode(1)
    1

interface A12
  fun ref m(x: U8, y: U8 = Fail()): U8
  fun box one() => None

interface B12
  fun val m(x: String): U8
  fun box two() => None

primitive P12
  fun get(): (A12 ref & B12 ref) ? => error

interface A13
  fun ref m(x: U8, y: U8): U8
  fun box one() => None

interface B13
  fun val m(x: U8): U8
  fun box two() => None

interface C13
  fun ref m(x: U8, y: U8): U8
  fun box three() => None

interface D13
  fun val m(x: U8): U8
  fun box four() => None

primitive P13
  fun get(): ((B13 ref & A13 ref) | (D13 ref & C13 ref)) ? => error

interface A14
  fun val m(x: U8): U8
  fun box one() => None

interface B14
  fun ref m(x: U8, y: U8): U8
  fun box two() => None

primitive P14
  fun get(): (A14 ref & B14 ref) ? => error
  fun apply(x: (A14 ref & B14 ref)): I32 =>
    @printf("%p\n".cstring(), addressof x.m)

struct S16
  new create() => None

interface A16
  fun val m(x: S16 val): U8
  fun box one() => None

interface B16
  fun ref m(x: U8): U8
  fun box two() => None

interface C16
  fun ref m(x: S16 ref): U8
  fun box one() => None

interface D16
  fun val m(x: U8): U8
  fun box two() => None

primitive P16
  fun get(): (A16 ref & B16 ref) ? => error
  fun get_struct(): (C16 ref & D16 ref) ? => error
  fun takes_struct(x: (C16 ref & D16 ref)): U8 => x.m(S16)
  fun struct_first(x: (A16 ref & B16 ref)): U8 => x.m(1)
  fun number_first(x: (B16 ref & A16 ref)): U8 => x.m(1)

interface A17
  fun ref m(x: U8): U8
  fun box one() => None

interface B17
  fun @m(): U8
  fun box two() => None

primitive P17
  fun get(): (A17 box & B17 box) ? => error
  fun apply[X: B17 box](x: X): U8 => x.m()

interface A18
  fun @m(a: (U32 | None)): (U32 | None)

interface B18
  fun m(a: U32): U32

primitive P18
  fun get(): (A18 ref & B18 ref) ? => error
  fun bare[X: A18 ref](x: X): (U32 | None) => x.m(None)
  fun not_bare[X: B18 ref](x: X): U32 => x.m(7)

interface A19
  fun @m(a: U32): U32

interface B19
  fun m[T: Any val](a: U32): U32

primitive P19
  fun get(): (A19 ref & B19 ref) ? => error
  fun bare[X: A19 ref](x: X): U32 => x.m(1)
  fun not_bare[X: B19 ref](x: X): U32 => x.m[U8](1)

interface A20
  fun @m(a: U32): U32

interface B20
  fun m[T: Any val](a: U32): U32 ?

primitive P20
  fun get(): (A20 ref & B20 ref) ? => error
  fun bare[X: A20 ref](x: X): U32 => x.m(1)
  fun not_bare[X: B20 ref](x: X): U32 ? => x.m[U8](1)?

interface A21
  fun @m(a: U32): U32

interface B21
  fun @m(a: U32, b: U32): U32

primitive P21
  fun get(): (A21 ref & B21 ref) ? => error
  fun one[X: A21 ref](x: X): U32 => x.m(1)
  fun two[X: B21 ref](x: X): U32 => x.m(1, 2)

interface A22
  fun @m(a: U32): U32
  fun box one() => None

interface B22
  fun m(a: U32, b: U32): U32
  fun box two() => None

interface C22
  fun m(a: U32, b: U32): U32
  fun box three() => None

type U22 is ((A22 ref & B22 ref) | (A22 ref & C22 ref))

primitive P22
  fun get(): U22 ? => error
  fun bare[X: A22 ref](x: X): U32 => x.m(1)
  fun not_bare[X: (B22 ref | C22 ref)](x: X): U32 => x.m(1, 2)

actor Main
  new create(env: Env) =>
    try P1(P1.get()?) else env.out.print("1") end
    try P2(P2.get()?) else env.out.print("2") end
    try P3(P3.get()?) else env.out.print("3") end
    try P4(P4.get()?) else env.out.print("4") end
    try P5(P5.get()?) else env.out.print("5") end
    try P6(P6.get()?) else env.out.print("6") end
    try P7(P7.get()?) else env.out.print("7") end
    try P8(P8.get()?) else env.out.print("8") end
    try P9.f(P9.get()?) else env.out.print("9 f") end
    try P9.g(P9.get()?) else env.out.print("9 g") end
    P10.positional(env.out)
    P10.named(env.out)
    try P11.get()? + P11.arg() else env.out.print("11") end
    try P12.get()?.m(1) else env.out.print("12") end
    try P13.get()?.m(1, 2) else env.out.print("13") end
    try P14(P14.get()?) else env.out.print("14") end
    try P16.struct_first(P16.get()?) else env.out.print("16 struct") end
    try P16.number_first(P16.get()?) else env.out.print("16 number") end
    try P16.takes_struct(P16.get_struct()?) else
      env.out.print("16 takes struct")
    end
    try P17[(A17 box & B17 box)](P17.get()?) else env.out.print("17") end
    try P18.bare[(A18 & B18)](P18.get()?) else env.out.print("18 bare 1") end
    try P18.bare[(B18 & A18)](P18.get()?) else env.out.print("18 bare 2") end
    try P18.not_bare[(A18 & B18)](P18.get()?) else env.out.print("18 fun 1") end
    try P18.not_bare[(B18 & A18)](P18.get()?) else env.out.print("18 fun 2") end
    try P19.bare[(A19 & B19)](P19.get()?) else env.out.print("19 bare 1") end
    try P19.bare[(B19 & A19)](P19.get()?) else env.out.print("19 bare 2") end
    try P19.not_bare[(A19 & B19)](P19.get()?) else env.out.print("19 fun 1") end
    try P19.not_bare[(B19 & A19)](P19.get()?) else env.out.print("19 fun 2") end
    try P20.bare[(A20 & B20)](P20.get()?) else env.out.print("20 bare 1") end
    try P20.bare[(B20 & A20)](P20.get()?) else env.out.print("20 bare 2") end
    try
      P20.not_bare[(A20 & B20)](P20.get()?)?
    else
      env.out.print("20 fun 1")
    end
    try
      P20.not_bare[(B20 & A20)](P20.get()?)?
    else
      env.out.print("20 fun 2")
    end
    try P21.one[(A21 & B21)](P21.get()?) else env.out.print("21 one 1") end
    try P21.one[(B21 & A21)](P21.get()?) else env.out.print("21 one 2") end
    try P21.two[(A21 & B21)](P21.get()?) else env.out.print("21 two 1") end
    try P21.two[(B21 & A21)](P21.get()?) else env.out.print("21 two 2") end
    try P22.bare[U22](P22.get()?) else env.out.print("22 bare") end
    try P22.not_bare[U22](P22.get()?) else env.out.print("22 fun") end
