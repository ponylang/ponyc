use "pony_test"
use "../workspace"

primitive \nodoc\ _MethodInfoTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_MethodInfoTest)
    test(_MethodInfoRangesTest)
    test(_MethodInfoRangesInSignatureTest)

class \nodoc\ iso _MethodInfoTest is UnitTest
  """
  A signature has all parts in the order of the source.
  """
  fun name(): String => "method_info/signature"

  fun apply(h: TestHelper) =>
    h.assert_eq[String](
      "fun ref f[A: B](a: U8, b: U8 = 1): U16 iftype A <: C ?",
      MethodInfo(
        "fun",
        "f",
        "ref",
        "[A: B]",
        [ParamInfo("a", "U8"); ParamInfo("b", "U8", "1")],
        "U16",
        "A <: C",
        true)
        .signature())
    h.assert_eq[String]("new create()", MethodInfo("new", "create").signature())

class \nodoc\ iso _MethodInfoRangesTest is UnitTest
  """
  The ranges of the parameters are in UTF-16 code units.
  """
  fun name(): String => "method_info/param_ranges"

  fun apply(h: TestHelper) =>
    let info =
      MethodInfo(
        "fun",
        "f",
        ""
        where params' =
          [ ParamInfo("a", "S", "\"\u00E9\"")
            ParamInfo("b", "S", "\"\U01F600\"")
            ParamInfo("c", "S") ])
    // 6 characters come before the first parameter. The emoji in the default
    // value of b has two code units.
    let expected = [as (USize, USize): (6, 16); (18, 29); (31, 35)]
    let ranges = info.param_ranges()
    h.assert_eq[USize](expected.size(), ranges.size())
    for (i, (first, last)) in expected.pairs() do
      try
        h.assert_eq[USize](first, ranges(i)?._1)
        h.assert_eq[USize](last, ranges(i)?._2)
      end
    end

class \nodoc\ iso _MethodInfoRangesInSignatureTest is UnitTest
  """
  Each range is that of the parameter in the signature.
  """
  fun name(): String => "method_info/param_ranges_in_signature"

  fun apply(h: TestHelper) ? =>
    let params =
      recover val
        [ParamInfo("a", "U8", "1"); ParamInfo("b", "U8"); ParamInfo("c", "S")]
      end
    let info = MethodInfo("fun", "f", "box", "[A: B = C]", params)
    let signature = info.signature()
    for (i, (first, last)) in info.param_ranges().pairs() do
      h.assert_eq[String](
        params(i)?.declaration(),
        signature.substring(first.isize(), last.isize()))
    end
