use ".."
use "pony_test"
use "files"
use "json"

primitive \nodoc\ _SignatureHelpIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_SigHelpSimpleParam0Test.create(server))
    test(_SigHelpFullLabelTest.create(server))
    test(_SigHelpMultiParam0Test.create(server))
    test(_SigHelpMultiParam1Test.create(server))
    test(_SigHelpMultiParam2Test.create(server))
    test(_SigHelpNotInCallTest.create(server))
    test(_SigHelpNoArgsTest.create(server))
    test(_SigHelpConstructorTest.create(server))
    test(_SigHelpConstructorOpenParenTest.create(server))
    test(_SigHelpConstructorCloseParenTest.create(server))
    test(_SigHelpCalleeTest.create(server))
    test(_SigHelpDocstringTest.create(server))
    test(_SigHelpParamTextTest.create(server))
    test(_SigHelpAfterCommaTest.create(server))
    test(_SigHelpAfterCommaMultilineTest.create(server))
    test(_SigHelpAfterOpenParenMultilineTest.create(server))
    test(_SigHelpMultilineArg0Test.create(server))
    test(_SigHelpMultilineArg1Test.create(server))
    test(_SigHelpMultilineArg2Test.create(server))
    test(_SigHelpBeMethodTest.create(server))
    test(_SigHelpPartialMethodTest.create(server))
    test(_SigHelpLambdaAndBareTest.create(server))
    test(_SigHelpPartialApplicationTest.create(server))
    test(_SigHelpObjectAndLambdaTest.create(server))
    test(_SigHelpDefaultValueTest.create(server))
    test(_SigHelpTextAndSpecialTest.create(server))
    test(_SigHelpNestedTest.create(server))
    test(_SigHelpGenericTest.create(server))
    test(_SigHelpNamedArgTest.create(server))
    test(_SigHelpReorderedNamedArgTest.create(server))
    test(_SigHelpReorderedNestedCalleeTest.create(server))
    test(_SigHelpDefaultRightOfCallTest.create(server))
    test(_SigHelpCompilerBuiltCallTest.create(server))
    test(_SigHelpOperatorArgTest.create(server))
    test(_SigHelpInheritedGenericTest.create(server))
    test(_SigHelpSynthesizedEqTest.create(server))
    test(_SigHelpLambdaTypeTest.create(server))

class \nodoc\ iso _SigHelpSimpleParam0Test is UnitTest
  """
  Cursor on `4` in `42` (line 62, col 25) inside `_SigTarget(0).simple(42)`.
  Expects signature for `simple` with activeParameter=0.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/simple_param0"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(62, 25, "simple", 0)])

class \nodoc\ iso _SigHelpFullLabelTest is UnitTest
  """
  Cursor on `4` in `42` (line 62, col 25) inside `_SigTarget(0).simple(42)`.
  Asserts the exact label "fun box simple(x: U32 val): U32 val", catching
  regressions in capability, parentheses, parameter list, or return type.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/full_label"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(
          62,
          25,
          "simple",
          0
          where expected_full_label' = "fun box simple(x: U32 val): U32 val")])

class \nodoc\ iso _SigHelpMultiParam0Test is UnitTest
  """
  Cursor on `1` (line 63, col 24) inside `multi(1, ...)` — first argument.
  Expects signature for `multi` with activeParameter=0.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/multi_param0"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(63, 24, "multi", 0)])

class \nodoc\ iso _SigHelpMultiParam1Test is UnitTest
  """
  Cursor on `h` in `"hello"` (line 63, col 28) — second argument of `multi`.
  Expects signature for `multi` with activeParameter=1.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/multi_param1"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(63, 28, "multi", 1)])

class \nodoc\ iso _SigHelpMultiParam2Test is UnitTest
  """
  Cursor on `t` in `true` (line 63, col 36) — third argument of `multi`.
  Expects signature for `multi` with activeParameter=2.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/multi_param2"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(63, 36, "multi", 2)])

class \nodoc\ iso _SigHelpNotInCallTest is UnitTest
  """
  Cursor on `s` in `simple` (line 48, col 10) — method declaration, not a call.
  Not inside a call expression — expects null / no signatures.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/not_in_call"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(48, 10, None, 0)])

class \nodoc\ iso _SigHelpNoArgsTest is UnitTest
  """
  Cursor on `s` in `no_args` (line 64, col 24) — call with no parameters.
  Expects signature for `no_args` with no activeParameter field (omitted for
  zero-param signatures per LSP 3.17 spec).
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/no_args"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(64, 24, "no_args", None)])

class \nodoc\ iso _SigHelpConstructorTest is UnitTest
  """
  Cursor on `0` (line 62, col 15) in `_SigTarget(0)` — a constructor call.
  Expects signature for `create` with activeParameter=0.
  Exercises the tk_new keyword branch in SignatureHelp.collect.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/constructor"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(62, 15, "create", 0, None, "v: U32 val")])

class \nodoc\ iso _SigHelpConstructorOpenParenTest is UnitTest
  """
  Cursor on `(` (line 62, col 14) in `_SigTarget(0)` — the open paren is
  before the first argument, so no signature help is returned.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/constructor_open_paren"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(62, 14, None)])

class \nodoc\ iso _SigHelpConstructorCloseParenTest is UnitTest
  """
  Cursor on `)` (line 62, col 16) in `_SigTarget(0).simple(42)` — the close
  paren is past the last argument of `_SigTarget(0)`, so no signature help
  is returned.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/constructor_close_paren"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(62, 16, None)])

class \nodoc\ iso _SigHelpCalleeTest is UnitTest
  """
  Four cursor positions on the callee of `.simple(42)` in line 62 — none
  inside the argument list, so all expect null / no signatures.

  (62, 17) — `.`          the dot before the method name
  (62, 18) — `s`          first character of method name
  (62, 23) — `e`          last  character of method name
  (62, 24) — `(`          open paren, before any argument
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/callee"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(62, 17, None)
        _SigHelpChecker(62, 18, None)
        _SigHelpChecker(62, 23, None)
        _SigHelpChecker(62, 24, None) ])

class \nodoc\ iso _SigHelpDocstringTest is UnitTest
  """
  Cursor on `4` in `42` (line 62, col 25) inside `simple(42)`.
  Verifies that signatures[0].documentation.value contains the
  method's docstring ("Returns x plus the stored value.").
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/docstring"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(62, 25, "simple", 0, "Returns x plus")])

class \nodoc\ iso _SigHelpParamTextTest is UnitTest
  """
  Cursor on `h` in `"hello"` (line 63, col 28) — second arg of `multi`.
  Verifies that the activeParameter's label offsets into signatures[0].label
  point to the second parameter.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/param_text"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(63, 28, "multi", 1, None, "b: String val")])

class \nodoc\ iso _SigHelpAfterCommaTest is UnitTest
  """
  Cursor on the space at (line 63, col 26) — immediately after the first `,`
  in `multi(1, "hello", true)`. This is where the cursor sits when VS Code
  triggers signatureHelp on the `,` character.

  The server scans forward from whitespace to the next argument token so
  the popup shows the correct parameter highlighted.
  Expects signature for `multi` with activeParameter=1.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/after_comma"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(63, 26, "multi", 1)])

class \nodoc\ iso _SigHelpAfterCommaMultilineTest is UnitTest
  """
  Cursor at (line 66, col 8) — one past the trailing `,` on `      1,`,
  in the multi-line `multi(...)` call. The next argument `"hello"` is
  on the following line (line 67, col 6).
  Expects signature for `multi` with activeParameter=1.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/after_comma_multiline"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(66, 8, "multi", 1)])

class \nodoc\ iso _SigHelpMultilineArg0Test is UnitTest
  """
  Cursor directly on `1` (line 66, col 6) — first arg of the multi-line call.
  Expects signature for `multi` with activeParameter=0.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/multiline_arg0"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(66, 6, "multi", 0)])

class \nodoc\ iso _SigHelpMultilineArg1Test is UnitTest
  """
  Cursor directly on `"` in `"hello"` (line 67, col 6) — second arg of the
  multi-line call. Expects signature for `multi` with activeParameter=1.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/multiline_arg1"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(67, 6, "multi", 1)])

class \nodoc\ iso _SigHelpMultilineArg2Test is UnitTest
  """
  Cursor directly on `t` in `true)` (line 68, col 6) — third arg of the
  multi-line call. Expects signature for `multi` with activeParameter=2.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/multiline_arg2"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(68, 6, "multi", 2)])

class \nodoc\ iso _SigHelpBeMethodTest is UnitTest
  """
  Cursor on `"` in `"hello"` (line 88, col 12) — first arg of `greet` behaviour.
  Exercises the tk_be branch in SignatureHelp.collect.
  Expects signature for `greet` with activeParameter=0.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/be_method"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(
          88,
          12,
          "greet",
          0
          where expected_full_label' =
            "be tag greet(name: String val, count: U32 val)")])

class \nodoc\ iso _SigHelpPartialMethodTest is UnitTest
  """
  Cursor on each argument in `_PartialMethods(1)?.maybe(2)?` (line 277).
  The labels of a partial constructor and a partial method end with a `?`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/partial_method"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(
          277,
          20,
          "create",
          0
          where expected_full_label' = "new ref create(a: U32 val) ?")
        _SigHelpChecker(
          277,
          30,
          "maybe",
          0
          where expected_full_label' =
            "fun box maybe(a: U32 val): String iso^ ?")])

class \nodoc\ iso _SigHelpLambdaAndBareTest is UnitTest
  """
  Cursor on `_a` in `f(_a)` (line 293), where `f` is a lambda. The compiler puts
  a type parameter in place of `this` in the type of its parameter.
  Then the cursor is on `1` in `bare(1)` (line 297), a call to a bare function.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/lambda_and_bare"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(
          293,
          6,
          "apply",
          0
          where expected_full_label' =
            "fun box apply(p1: this->A!): U32 val")
        _SigHelpChecker(
          297,
          26,
          "bare",
          0
          where expected_full_label' = "fun @bare(a: U32 val): None val")])

class \nodoc\ iso _SigHelpAfterOpenParenMultilineTest is UnitTest
  """
  Cursor at (line 65, col 24) — one past the `(` on `    _SigTarget(0).multi(`.
  The `(` trigger character fires here; the first argument is on the next line.
  Expects signature for `multi` with activeParameter=0.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/after_open_paren_multiline"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(65, 24, "multi", 0)])

class \nodoc\ iso _SigHelpNestedTest is UnitTest
  """
  Cursor positions inside
  `_SigTarget(_SigTarget(0).simple(1)).multi(2, "nested", false)`
  (line 69, 0-indexed).

  Verifies that the server resolves the innermost enclosing call at each
  cursor position, and that positions on a callee or open-paren of an inner
  call fall through to the surrounding outer call's signature.

  (69, 15) — `_` of inner `_SigTarget`, first token of the outer
    constructor's argument: expects `create` (outer constructor),
    activeParameter=0.
  (69, 26) — `0` inside the innermost `_SigTarget(0)` constructor:
    expects `create` (inner constructor), activeParameter=0.
  (69, 28) — `.` before `simple`, the callee of `simple(1)`:
    inner call is skipped; enclosing outer constructor gives
    `create`, activeParameter=0.
  (69, 34) — `e`, last character of `simple` (still on the callee):
    same skip behaviour; `create`, activeParameter=0.
  (69, 35) — `(` of `simple(1)`, before its first argument: the
    outer constructor gives `create`, activeParameter=0.
  (69, 36) — `1` inside `simple(1)` (the outer constructor's argument):
    expects `simple`, activeParameter=0.
  (69, 46) — `2`, the first argument of the outermost `multi(...)` call:
    expects `multi`, activeParameter=0.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/nested"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(69, 15, "create", 0)
        _SigHelpChecker(69, 26, "create", 0)
        _SigHelpChecker(69, 28, "create", 0)
        _SigHelpChecker(69, 34, "create", 0)
        _SigHelpChecker(69, 35, "create", 0)
        _SigHelpChecker(69, 36, "simple", 0)
        _SigHelpChecker(69, 46, "multi", 0) ])

class \nodoc\ iso _SigHelpGenericTest is UnitTest
  """
  Cursor on first `_n` (line 108, col 36) inside
  `_GenericSigPrimitive.typed[U32](_n, _n)`.
  Exercises the type parameters in the label: "typed[" verifies that
  type params are included in the label.
  Explicit type args are required because Pony cannot infer method-level type
  parameters. After typecheck, expr_qualify transforms TK_QUALIFY into a
  TK_FUNREF node whose child(0) is the original inner TK_FUNREF; the
  implementation detects this and descends to the inner ref for definitions().
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/generic"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(109, 36, "typed[", 0)])

class \nodoc\ iso _SigHelpNamedArgTest is UnitTest
  """
  Four cursor positions across two named-arg calls in `_NamedArgUser.apply`.

  After typecheck the compiler resolves named args into positional order, so
  named-arg VALUES behave exactly like positional args and activeParameter is
  correct. Named-arg NAMES (the identifiers before `=`) are not in any arg
  slot and return no signature help.

  Line 133 (0-indexed): all-named —
    `multi(where a = U8(1), b = "hello", c = false)`
    (133, 41) — `b`, a named-arg name: expects no signature help.
    (133, 45) — `"hello"`, a named-arg value: expects `multi`,
      activeParameter=1.

  Line 134 (0-indexed): mixed — `multi(1 where b = "hello", c = false)`
    (134, 36) — `"hello"`, named-arg value for `b`: expects `multi`,
      activeParameter=1.
    (134, 32) — `b`, a named-arg name: expects no signature help.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/named_arg"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(133, 41, None)
        _SigHelpChecker(133, 45, "multi", 1)
        _SigHelpChecker(134, 36, "multi", 1)
        _SigHelpChecker(134, 32, None) ])

class \nodoc\ iso _SigHelpReorderedNamedArgTest is UnitTest
  """
  `multi(where c = true, b = "hello", a = 1)` (line 207): the value for the
  first parameter is written last.

  (207, 34) — `true`: expects `multi`, activeParameter=2.
  (207, 44) — `"hello"`: expects `multi`, activeParameter=1.
  (207, 57) — `1`: expects `multi`, activeParameter=0.
  (207, 40) — `b`, a named-arg name: expects no signature help.

  `multi(1 where c = true, b = "hello")` (line 209): the first written
  argument is positional.

  (209, 24) — `1`: expects `multi`, activeParameter=0.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/reordered_named_arg"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(207, 34, "multi", 2)
        _SigHelpChecker(207, 44, "multi", 1)
        _SigHelpChecker(207, 57, "multi", 0)
        _SigHelpChecker(207, 40, None)
        _SigHelpChecker(209, 24, "multi", 0) ])

class \nodoc\ iso _SigHelpReorderedNestedCalleeTest is UnitTest
  """
  Cursor on `simple` (line 208, col 48), the callee of a call inside the
  first written argument of `multi`, which is for its last parameter.
  Expects `multi`, activeParameter=2.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/reordered_nested_callee"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(208, 48, "multi", 2)])

class \nodoc\ iso _SigHelpDefaultRightOfCallTest is UnitTest
  """
  Cursor on `5` (line 222, col 39) in `target(where b = 5)`. The compiler fills
  in the default value of the first parameter, which is written further right
  on the same line. Expects `target`, activeParameter=1.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/default_right_of_call"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [_SigHelpChecker(222, 39, "target", 1)])

class \nodoc\ iso _SigHelpCompilerBuiltCallTest is UnitTest
  """
  The cursor is on part of a call that the compiler builds, to the left of
  that call's first argument. Help must not show the compiler-built call.

  (238, 4) — `target` in `target~multi(1)`, an argument of a
    compiler-generated constructor call: expects no signature help.
  (239, 7) — `?` in `n +? n`, part of the call to `add_partial`: expects no
    signature help.
  (240, 21) — `?` in `target.simple(n -? n)`, part of the call to
    `sub_partial` inside the argument of `simple`: expects `simple`,
    activeParameter=0.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/compiler_built_call"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(238, 4, None)
        _SigHelpChecker(239, 7, None)
        _SigHelpChecker(240, 21, "simple", 0) ])

class \nodoc\ iso _SigHelpOperatorArgTest is UnitTest
  """
  The first argument is an operator expression whose AST node is at the
  operator, and the cursor is on its left side. Expects `_take`,
  activeParameter=0.

  (257, 10) — `n` in `_take(n is None, m)`.
  (258, 10) — `n` in `_take(n as U32, m)`.
  (259, 10) — `v` in `_take(v = m, m)`.
  (260, 10) — `n` in `_take(n isnt None, m)`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/operator_arg"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(257, 10, "_take", 0)
        _SigHelpChecker(258, 10, "_take", 0)
        _SigHelpChecker(259, 10, "_take", 0)
        _SigHelpChecker(260, 10, "_take", 0) ])

class \nodoc\ iso _SigHelpPartialApplicationTest is UnitTest
  """
  In a partial application, help shows the applied method. On the receiver, it
  shows the call around the partial application, if there is one.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/partial_application"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/_compiler_calls.pony",
      [ _SigHelpChecker(21, 12, "fun box three(", 0)
        _SigHelpChecker(21, 24, "fun box three(", 2)
        _SigHelpChecker(22, 22, "fun box three(", 2)
        _SigHelpChecker(22, 29, "fun box three(", 0)
        _SigHelpChecker(23, 4, None)
        _SigHelpChecker(24, 19, "fun box generic[", 0)
        _SigHelpChecker(26, 6, "fun box three(", 0)
        _SigHelpChecker(27, 6, "fun box three(", 1)
        _SigHelpChecker(28, 18, "fun box three(", 0)
        _SigHelpChecker(28, 10, "fun box any(", 0)
        _SigHelpChecker(29, 10, "fun box any(", 0)
        _SigHelpChecker(30, 24, "new ref create(n: U32", 0)
        _SigHelpChecker(31, 16, "be tag behave(", 0)
        _SigHelpChecker(49, 13, "fun box behave(", 0)
        _SigHelpChecker(50, 21, "fun box any(", 0)
        _SigHelpChecker(50, 15, "fun box any(", 0) ])

class \nodoc\ iso _SigHelpObjectAndLambdaTest is UnitTest
  """
  An object literal and a lambda are calls to a constructor that the compiler
  makes. Help shows the call around them.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/object_and_lambda"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/_compiler_calls.pony",
      [ _SigHelpChecker(32, 10, "fun box any(", 0)
        _SigHelpChecker(33, 10, "fun box any(", 0)
        _SigHelpChecker(33, 30, "fun box any(", 0)
        _SigHelpChecker(34, 23, "fun box any(", 0)
        _SigHelpChecker(46, 23, "fun box any(", 0) ])

class \nodoc\ iso _SigHelpDefaultValueTest is UnitTest
  """
  A call that leaves out its arguments has default values as arguments, or,
  through a trait, nodes without a value. On its callee, help shows the called
  method, as it does for a method without parameters, unless the compiler added
  the call, as in `String` for `String.create()`. On a default value in a
  declaration, help doesn't show the declared method, even if a call above it
  uses that default value.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/default_value"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/_compiler_calls.pony",
      [ _SigHelpChecker(35, 6, "fun box loc(", 0)
        _SigHelpChecker(
          37,
          4,
          "with_default",
          0
          where expected_full_label' =
            "fun box with_default(n: U32 val = U32(16)): None val")
        _SigHelpChecker(
          83,
          6,
          "with_default",
          0
          where expected_full_label' =
            "fun box with_default(n: U32 val = 24): None val")
        _SigHelpChecker(84, 6, None)
        _SigHelpChecker(84, 22, "fun box after(", 1)
        _SigHelpChecker(38, 4, "new ref create(n: U32", 0)
        _SigHelpChecker(53, 4, "fun box apply(", 0)
        _SigHelpChecker(36, 13, "fun box string(", 0)
        _SigHelpChecker(39, 10, "fun box any(", 0)
        _SigHelpChecker(29, 6, None)
        _SigHelpChecker(41, 32, "new val create(value", 0)
        _SigHelpChecker(57, 21, None)
        _SigHelpChecker(55, 18, None)
        _SigHelpChecker(32, 6, None)
        _SigHelpChecker(55, 34, "fun box after(", 1) ])

class \nodoc\ iso _SigHelpTextAndSpecialTest is UnitTest
  """
  The default value of the first parameter has characters outside of ASCII. The
  range of the second parameter is still right. For a method with a specialized
  version, help shows the one without a guard.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/text_and_special"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/_compiler_calls.pony",
      [ _SigHelpChecker(
          60,
          21,
          "text",
          1
          where expected_param_text' = "n: U32 val = 1")
        _SigHelpChecker(
          61,
          19,
          "special",
          0
          where expected_full_label' =
            "fun box special[B: Any val](b: B): None val") ])

class val _SigHelpChecker
  """
  Validates a textDocument/signatureHelp response.
  When expected_label_fragment is None, expects a null result (no call context).
  Otherwise checks that signatures[0].label contains the fragment and that
  activeParameter equals expected_active_param.

  Optional: expected_doc_fragment checks that
  signatures[0].documentation.value contains the given string.

  Optional: expected_param_text checks that the offsets in
  signatures[0].parameters[activeParameter].label, which are in UTF-16 code
  units, are those of the given text in the label.

  Optional: expected_full_label asserts exact label equality, catching
  regressions in capability, parentheses, parameter list, or return type.
  """
  let _line: I64
  let _character: I64
  let _expected_label_fragment: (String val | None)
  let _expected_active_param: (I64 | None)
  let _expected_doc_fragment: (String val | None)
  let _expected_param_text: (String val | None)
  let _expected_full_label: (String val | None)

  new val create(
    line': I64,
    character': I64,
    expected_label_fragment': (String val | None),
    expected_active_param': (I64 | None) = 0,
    expected_doc_fragment': (String val | None) = None,
    expected_param_text': (String val | None) = None,
    expected_full_label': (String val | None) = None)
  =>
    _line = line'
    _character = character'
    _expected_label_fragment = expected_label_fragment'
    _expected_active_param = expected_active_param'
    _expected_doc_fragment = expected_doc_fragment'
    _expected_param_text = expected_param_text'
    _expected_full_label = expected_full_label'

  fun lsp_method(): String =>
    Methods.text_document().signature_help()

  fun lsp_params(): (None | JSONObject) =>
    JSONObject.update(
      "position",
      JSONObject.update("line", _line).update("character", _character))

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    var ok = true
    match \exhaustive\ _expected_label_fragment
    | None =>
      // Expect no signatures (null result or empty signatures array)
      try
        let sigs = JSONNav(res.result)("signatures").as_array()?
        if sigs.size() > 0 then
          ok = false
          h.log("Expected no signature help but got: " + res.string())
        end
      end
    | let expected_label: String val =>
      let sigs =
        try JSONNav(res.result)("signatures").as_array()?
        else
          h.fail(
            "signatureHelp response missing signatures[] for '" +
            expected_label + "': " + res.string())
          return false
        end
      if not h.assert_true(sigs.size() > 0, "Expected signatures array") then
        return false
      end
      let label =
        try JSONNav(sigs(0)?)("label").as_string()?
        else
          h.fail(
            "signatureHelp response missing signatures[0].label for '" +
            expected_label + "': " + res.string())
          return false
        end
      if not h.assert_true(
        label.contains(expected_label),
        "Expected label to contain '" + expected_label + "', got: " + label)
      then
        ok = false
      end
      match \exhaustive\ _expected_full_label
      | let full_label: String val =>
        if not h.assert_eq[String](
          full_label,
          label,
          "Expected exact label '" + full_label + "', got: " + label)
        then
          ok = false
        end
      | None => None
      end
      match \exhaustive\ _expected_active_param
      | None =>
        // Zero-param signature: activeParameter must be absent.
        try
          let unexpected_active =
            JSONNav(res.result)("activeParameter").as_i64()?
          if not h.assert_true(
            false,
            "Expected activeParameter absent for zero-param signature, got: " +
            unexpected_active.string())
          then
            ok = false
          end
        end
      | let expected_active: I64 =>
        let active =
          try JSONNav(res.result)("activeParameter").as_i64()?
          else
            h.fail(
              "signatureHelp response missing activeParameter for '" +
              expected_label + "': " + res.string())
            return false
          end
        if not h.assert_eq[I64](
          expected_active,
          active,
          "activeParameter: expected " + expected_active.string() +
          ", got " + active.string())
        then
          ok = false
        end
      end
      match \exhaustive\ _expected_doc_fragment
      | let expected_doc: String val =>
        try
          let doc_val =
            JSONNav(sigs(0)?)("documentation")("value").as_string()?
          if not h.assert_true(
            doc_val.contains(expected_doc),
            "Expected doc to contain '" + expected_doc +
            "', got: " + doc_val)
          then
            ok = false
          end
        else
          ok = false
          h.log("Expected documentation field in: " + res.string())
        end
      | None => None
      end
      match \exhaustive\ _expected_param_text
      | let expected_text: String val =>
        try
          let params_arr =
            JSONNav(sigs(0)?)("parameters").as_array()?
          let active_idx =
            JSONNav(res.result)("activeParameter").as_i64()?.usize()
          let param_offsets =
            JSONNav(params_arr(active_idx)?)("label").as_array()?
          let p_start = JSONNav(param_offsets(0)?).as_i64()?
          let p_end = JSONNav(param_offsets(1)?).as_i64()?
          let param_text = _utf16_slice(label, p_start.usize(), p_end.usize())
          if not h.assert_eq[String](expected_text, param_text)
          then
            ok = false
          end
        else
          ok = false
          h.log(
            "Expected parameter offsets for '" + expected_text +
            "' in: " + res.string())
        end
      | None => None
      end
    end
    ok

  fun _utf16_slice(text: String, first: USize, last: USize): String =>
    """
    Return the part of `text` between two offsets in UTF-16 code units.
    """
    let result = recover String end
    var offset: USize = 0
    for char in text.runes() do
      if (offset >= first) and (offset < last) then result.push_utf32(char) end
      offset = offset + if char > 0xFFFF then 2 else 1 end
    end
    consume result

class \nodoc\ iso _SigHelpInheritedGenericTest is UnitTest
  """
  Cursor on `7` (line 154, col 42) inside
  `_SigInheritedHolder[None].picked[U32](7)`. `picked` is inherited from a
  trait, and `_SigInheritedHolder` has its own type parameter `R`. The label
  shows the method's type parameter with the name written in the trait.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/inherited_generic"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(
          154,
          42,
          "picked[",
          0
          where expected_full_label' =
            "fun box picked[R: Any val](x: R): R")])

class \nodoc\ iso _SigHelpSynthesizedEqTest is UnitTest
  """
  Cursor on `_s` (line 171, col 25) inside `_SigSynthesizedEq.eq(_s)`. The
  compiler synthesizes `eq` with a hygienic parameter name. The label shows
  the parameter as `that`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/synthesized_eq"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(
          171,
          25,
          "eq",
          0
          where expected_full_label' =
            "fun box eq(that: _SigSynthesizedEq val): Bool val")])

class \nodoc\ iso _SigHelpLambdaTypeTest is UnitTest
  """
  Cursor on `2` (line 185, col 10) inside `cb(1, 2)`, where `cb` has a lambda
  type. The compiler adds the lambda type's `apply` with hygienic parameter
  names. The label shows them as `p1` and `p2`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "signature_help/integration/lambda_type"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "signature_help/signature_help.pony",
      [ _SigHelpChecker(
          185,
          10,
          "apply",
          1
          where expected_full_label' =
            "fun box apply(p1: U32 val, p2: U16 val): Bool val")])
