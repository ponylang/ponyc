use "pony_test"
use "../workspace"

primitive \nodoc\ _DefaultValueSourceTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_DefaultValueSourceTest)
    test(_DefaultValueSourcePositionTest)
    test(_DefaultValueSourceInvalidTest)
    test.property(_DefaultValueSourceProperty)

class \nodoc\ iso _DefaultValueSourceTest is UnitTest
  """
  The text of a default value ends where the parameter ends. It is `...` if it
  has more than one line, and None if there is no default value.
  """
  fun name(): String => "default_value_source/text"

  fun apply(h: TestHelper) =>
    for (parameter, expected) in
      [ as (String, (String | None)):
        ("a: U32)", None)
        ("a: U32, b: U32 = 1)", None)
        ("a: U32 = 1)", "1")
        ("a: U32=1, b: U32 = 2)", "1")
        ("a: U32 = 1 + 2 )", "1 + 2")
        ("A: Any #share = String]", "String")
        ("A = Array[(U8, U16)], B]", "Array[(U8, U16)]")
        ("a: F = f(1, [2; 3], {(x: U8 = 4) => x}))",
          "f(1, [2; 3], {(x: U8 = 4) => x})")
        ("f: {(U8, U16): U8} = g)", "g")
        ("a: String = \"),\" + \"\\\",\")", "\"),\" + \"\\\",\"")
        ("a: String = \"\"\"a \"b\", c)\"\"\"\")", "\"\"\"a \"b\", c)\"\"\"\"")
        ("a: String = \"\", b: U8)", "\"\"")
        ("a: U8 = ')', b: U8)", "')'")
        ("a: U8 = '\\'', b: U8)", "'\\''")
        ("a': U8 = b' + c'', d: U8)", "b' + c''")
        ("a: U8 /* = 1, */ = 2 /* ), /* */ ) */, b: U8)", "2")
        ("a: U8 = 1 // one, two)\n  )", "1")
        ("a: U8 // = 1\n = 2)", "2")
        ("a: U8 = 4 / 2)", "4 / 2")
        ("a: Bool = 1 == 2, b: U8)", "1 == 2")
        ("a: U8 /* /* */ = 1, */ = 2, b: U8)", "2")
        ("a: U8 = with x = f(), y = g() do x end, b: U8)",
          "with x = f(), y = g() do x end")
        ("a: U8 = if \\likely, foo\\ b then 1 else 2 end, c: U8)",
          "if \\likely, foo\\ b then 1 else 2 end")
        ("a: U8 = if \\likely /* \\ */\\ b then 1 else 2 end)",
          "if \\likely /* \\ */\\ b then 1 else 2 end")
        ("a: U8 = if \\hint'('\\\\')\\ b then 1 else 2 end)",
          "if \\hint'('\\\\')\\ b then 1 else 2 end")
        ("a: U8 = while b do 1 else 2 end, c: U8)",
          "while b do 1 else 2 end")
        ("a: U8 = B' + x_' + n1', b: U8)", "B' + x_' + n1'")
        ("a: U8 = /* one, */ 2)", "2")
        ("a: U8 = // one\n  2)", "2")
        ("a: U8 = 1 /* c */\t)", "1")
        ("a: U8 = 1 /* c */\r\n  )", "1")
        ("a: U8 = 1 // c", "1")
        ("a: U8 = 1 /* c", None)
        ("a: U8 =\n    if b then\n  1 else 2 end)", "...")
        ("a: U8 =\n    1,\n  b: U8)", "1")
        ("a: String = \"\u00E9\")", "\"\u00E9\"")
        ("a: U8 = 1", "1")
        ("a: U8 = f(", "f(")
        ("a: U8 = \"", None)
        ("a", None)
      ].values()
    do
      match (expected, DefaultValueSource(parameter, 1, 1))
      | (let e: String, let actual: String) =>
        h.assert_eq[String](e, actual, parameter)
      | (None, None) => None
      else
        h.fail("wrong result for " + parameter)
      end
    end

class \nodoc\ iso _DefaultValueSourcePositionTest is UnitTest
  """
  The search starts at the given position.
  """
  fun name(): String => "default_value_source/position"

  fun apply(h: TestHelper) ? =>
    let source = "fun f(\n  a: U8 = 1,\n  b: U8 = 2, c: U8 = 3)\n"
    for (line, col, expected) in
      [ as (USize, USize, String):
        (2, 3, "1"); (3, 3, "2"); (3, 14, "3") ].values()
    do
      h.assert_eq[String](
        expected, DefaultValueSource(source, line, col) as String)
    end
    h.assert_true(DefaultValueSource(source, 9, 1) is None)

class \nodoc\ iso _DefaultValueSourceInvalidTest is UnitTest
  """
  A byte that isn't valid in UTF-8 becomes a replacement character.
  """
  fun name(): String => "default_value_source/invalid_utf8"

  fun apply(h: TestHelper) ? =>
    let source: String =
      recover String .> append("a: S = \"x") .> push(0xE9) .> append("\")") end
    h.assert_eq[String](
      "\"x\uFFFD\"", DefaultValueSource(source, 1, 1) as String)

class \nodoc\ iso _DefaultValueSourceProperty is Property[Array[String]]
  """
  A default value on one line comes back unchanged, whatever is around it.
  """
  fun name(): String => "default_value_source/unchanged"

  fun gen(): Generator[Array[String]] =>
    let parts =
      [ "x''"; "B_1'"; "2"; "=="; "<="; "/"; "-"; "\"),=\\\"\""; "\"\""
        "\"\"\"a, \"b\")\\\"\"\"\""; "')'"; "'\\''"; "'\"'"; "f(a, b = 1)"
        "[1; 2]"; "{(x: U8 = 1, y: U8) => x}"; "Map[A, (B, C)]"; "do"
        "with a = 1, b = 2 do 3 end"; "\\likely, foo\\"
        "a /* ), /* = */ , */ b" ]
    Generators.array_of[String](
      Generators.one_of[String](parts), 1, 8)

  fun ref property(parts: Array[String], h: PropertyHelper) =>
    let value: String = " ".join(parts.values())
    for before in [""; " "; " /* = , /* ) */ ] */\t"; " // = )\n"].values() do
      for after in [", b: U8 = 9)"; ")"; "]"; " // , 1\n)"].values() do
        let source: String = "a': U8" + before + "=" + before + value + after
        match DefaultValueSource(source, 1, 1)
        | let text: String => h.assert_eq[String](value, text, source)
        else
          h.fail("no default value in " + source)
        end
      end
    end
