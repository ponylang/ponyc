use "pony_test"
use "../workspace"

primitive \nodoc\ _InlayHintSourceTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_InlayHintSourceAnnotationEndTest)
    test(_InlayHintSourceScanToCloseParenSimpleTest)
    test(_InlayHintSourceScanToCloseParenNestedTest)
    test(_InlayHintSourceScanToCloseParenBracketsTest)
    test(_InlayHintSourceScanToCloseParenMultilineTest)
    test(_InlayHintSourceScanToCloseParenErrorTest)
    test(_InlayHintSourceScanToCloseParenStringLiteralTest)
    test(_InlayHintSourceScanToCloseParenCharLiteralTest)
    test(_InlayHintSourceScanToCloseParenEscapedDelimiterTest)
    test(_InlayHintSourceScanToCloseParenParensInBracketsTest)

class \nodoc\ iso _InlayHintSourceAnnotationEndTest is UnitTest
  fun name(): String => "inlay_hint_source/annotation_end"

  fun apply(h: TestHelper) =>
    h.assert_eq[USize](2, InlayHintSource.annotation_end("x /*", 1))
    h.assert_eq[USize](5, InlayHintSource.annotation_end("q: U = y, r", 1))
    h.assert_eq[USize](4, InlayHintSource.annotation_end("q: U, r: U)", 1))
    h.assert_eq[USize](4, InlayHintSource.annotation_end("q: U) => q", 1))
    h.assert_eq[USize](
      27, InlayHintSource.annotation_end("q: {(A, B[C, D]): (E | F)} = y", 1))
    h.assert_eq[USize](4, InlayHintSource.annotation_end("q: U", 1))

class \nodoc\ iso _InlayHintSourceScanToCloseParenSimpleTest is UnitTest
  fun name(): String => "inlay_hint_source/scan_to_close_paren/simple"

  fun apply(h: TestHelper) =>
    try
      let params = "f(x': U8, y: U8 = (\\ann /* ) */\\ 1))"
      h.assert_eq[USize](
        params.size(), InlayHintSource.scan_to_close_paren(params, 1)?)
      let j_after = InlayHintSource.scan_to_close_paren("f()", 1)?
      h.assert_eq[USize](3, j_after)
    else
      h.fail("unexpected error")
    end

class \nodoc\ iso _InlayHintSourceScanToCloseParenNestedTest is UnitTest
  fun name(): String => "inlay_hint_source/scan_to_close_paren/nested"

  fun apply(h: TestHelper) =>
    try
      let j_after = InlayHintSource.scan_to_close_paren("f(g())", 1)?
      h.assert_eq[USize](6, j_after)
    else
      h.fail("unexpected error")
    end

class \nodoc\ iso _InlayHintSourceScanToCloseParenBracketsTest is UnitTest
  fun name(): String => "inlay_hint_source/scan_to_close_paren/brackets"

  fun apply(h: TestHelper) =>
    try
      let j_after = InlayHintSource.scan_to_close_paren("f[T]()", 1)?
      h.assert_eq[USize](6, j_after)
    else
      h.fail("unexpected error")
    end

class \nodoc\ iso _InlayHintSourceScanToCloseParenErrorTest is UnitTest
  fun name(): String => "inlay_hint_source/scan_to_close_paren/error"

  fun apply(h: TestHelper) =>
    h.assert_true(
      try
        InlayHintSource.scan_to_close_paren("f(", 1)?
        false
      else
        true
      end)

class \nodoc\ iso _InlayHintSourceScanToCloseParenStringLiteralTest is UnitTest
  fun name(): String => "inlay_hint_source/scan_to_close_paren/string_literal"

  fun apply(h: TestHelper) =>
    try
      let j_after = InlayHintSource.scan_to_close_paren("f(\")\")", 1)?
      h.assert_eq[USize](6, j_after)
    else
      h.fail("unexpected error")
    end

class \nodoc\ iso _InlayHintSourceScanToCloseParenCharLiteralTest is UnitTest
  fun name(): String => "inlay_hint_source/scan_to_close_paren/char_literal"

  fun apply(h: TestHelper) =>
    try
      let j_after = InlayHintSource.scan_to_close_paren("f(')')", 1)?
      h.assert_eq[USize](6, j_after)
    else
      h.fail("unexpected error")
    end

class \nodoc\ iso _InlayHintSourceScanToCloseParenEscapedDelimiterTest
  is UnitTest
  fun name(): String =>
    "inlay_hint_source/scan_to_close_paren/escaped_delimiter"

  fun apply(h: TestHelper) =>
    try
      let j_after = InlayHintSource.scan_to_close_paren("f(\"a\\\")\")", 1)?
      h.assert_eq[USize](9, j_after)
    else
      h.fail("unexpected error")
    end

class \nodoc\ iso _InlayHintSourceScanToCloseParenParensInBracketsTest
  is UnitTest
  fun name(): String =>
    "inlay_hint_source/scan_to_close_paren/parens_in_brackets"

  fun apply(h: TestHelper) =>
    try
      let j_after = InlayHintSource.scan_to_close_paren("f[()]()", 1)?
      h.assert_eq[USize](7, j_after)
    else
      h.fail("unexpected error")
    end

class \nodoc\ iso _InlayHintSourceScanToCloseParenMultilineTest is UnitTest
  fun name(): String => "inlay_hint_source/scan_to_close_paren/multiline"

  fun apply(h: TestHelper) =>
    try
      let j_after = InlayHintSource.scan_to_close_paren("f(\n)", 1)?
      h.assert_eq[USize](4, j_after)
    else
      h.fail("unexpected error")
    end
