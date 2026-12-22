primitive Show
  fun apply(x: Any val): String =>
    match x
    | let y: U8 => "U8 " + y.string()
    | let y: U16 => "U16 " + y.string()
    | let y: String => y
    else
      "none"
    end

interface I1
  fun ref m(x: (U8, (String | None))): String
  fun box one() => None

interface I2
  fun ref m(x: ((U8 | None), String)): String
  fun box two() => None

interface I3
  fun ref m(x: (None, (String | None))): String
  fun box one() => None

interface I4
  fun ref m(x: ((U16 | None), None)): String
  fun box two() => None

interface U1
  fun ref m(x: ((U8, (String | None)) | ((U8 | None), String))): String

interface U2
  fun ref m(x: ((None, (String | None)) | ((U16 | None), None))): String

interface N1
  fun ref nested(x: (Bool, ((U8, (String | None)) | ((U8 | None), String))))
    : String

interface N2
  fun ref nested(x: (Bool, ((None, (String | None)) | ((U16 | None), None))))
    : String

class C
  new create() => None

  fun box m(x: ((U8 | U16 | None), (String | None))): String =>
    Show(x._1) + "/" + Show(x._2)

  fun box nested(x: (Bool, ((U8 | U16 | None), (String | None)))): String =>
    x._1.string() + "/" + Show(x._2._1) + "/" + Show(x._2._2)

  fun box one() => None
  fun box two() => None

actor Main
  new create(env: Env) =>
    let c = C
    env.out.print(isect1(c))
    env.out.print(isect2(c))
    env.out.print(union1(c))
    env.out.print(union2(c))
    env.out.print(nested1(c))
    env.out.print(nested2(c))

  fun isect1(x: (I1 ref & I2 ref)): String =>
    x.m((7, "a")) + " " + x.m((8, None))

  fun isect2(x: (I4 ref & I3 ref)): String =>
    x.m((None, None)) + " " + x.m((U16(9), None))

  fun union1(x: U1 ref): String =>
    x.m((7, "a")) + " " + x.m((8, None)) + " " + x.m((None, "b"))

  fun union2(x: U2 ref): String =>
    x.m((None, None)) + " " + x.m((U16(9), None)) + " " + x.m((None, "c"))

  fun nested1(x: N1 ref): String =>
    x.nested((true, (7, "a"))) + " " + x.nested((false, (8, None))) + " " +
      x.nested((true, (None, "b")))

  fun nested2(x: N2 ref): String =>
    x.nested((true, (None, None))) + " " +
      x.nested((false, (U16(9), None))) + " " + x.nested((true, (None, "c")))
