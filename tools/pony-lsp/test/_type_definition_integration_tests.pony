use ".."
use "pony_test"
use "files"
use "json"
use "collections"

primitive \nodoc\ _TypeDefinitionIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_TypeDefinitionLocalVarIntegrationTest.create(server))
    test(_TypeDefinitionParamIntegrationTest.create(server))
    test(_TypeDefinitionNoTypeIntegrationTest.create(server))
    test(_TypeDefinitionInferredIntegrationTest.create(server))
    test(_TypeDefinitionUnionIntegrationTest.create(server))
    test(_TypeDefinitionNarrowedTypeParamTest.create(server))

class \nodoc\ iso _TypeDefinitionLocalVarIntegrationTest is UnitTest
  """
  Cursor on `obj` in `demo()` (line 28, col 4) — explicitly annotated let.
  type_definition.pony layout (0-indexed lines/cols):
    line 21:  class _TypeDefTarget          target declaration (21,0)-(23,8)
    line 25:  class _TypeDefUser
    line 26:    fun demo() =>
    line 27:      let obj: _TypeDefTarget = ...
    line 28:      obj                            obj at (28,4)

  Expects type definition at class _TypeDefTarget (21,0)-(23,8).
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "type_definition/integration/local_var"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "type_definition/type_definition.pony",
      [ _TypeDefinitionChecker(
          28,
          4,
          [("type_definition.pony", (21, 0), (23, 8))])])

class \nodoc\ iso _TypeDefinitionParamIntegrationTest is UnitTest
  """
  Cursor on `target` in `with_param()` (line 31, col 4) — typed parameter.
  type_definition.pony layout (0-indexed lines/cols):
    line 21:  class _TypeDefTarget          target declaration (21,0)-(23,8)
    line 30:    fun with_param(target: _TypeDefTarget) =>
    line 31:      target                             target at (31,4)

  Expects type definition at class _TypeDefTarget (21,0)-(23,8).
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "type_definition/integration/param"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "type_definition/type_definition.pony",
      [ _TypeDefinitionChecker(
          31,
          4,
          [("type_definition.pony", (21, 0), (23, 8))])])

class \nodoc\ iso _TypeDefinitionNoTypeIntegrationTest is UnitTest
  """
  Cursor on the `class` keyword of _TypeDefUser (line 25, col 0) — keywords
  have no type. Expects an empty result.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "type_definition/integration/no_type"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "type_definition/type_definition.pony",
      [ _TypeDefinitionChecker(25, 0, [])])

class \nodoc\ iso _TypeDefinitionInferredIntegrationTest is UnitTest
  """
  Cursor on `x` in `inferred_demo()` (line 35, col 4) — type inferred from
  `_TypeDefTarget.create()`, no explicit annotation.
  type_definition.pony layout (0-indexed lines/cols):
    line 21:  class _TypeDefTarget          target declaration (21,0)-(23,8)
    line 33:    fun inferred_demo() =>
    line 34:      let x = _TypeDefTarget.create()
    line 35:      x                              x at (35,4)

  Expects type definition at class _TypeDefTarget (21,0)-(23,8).
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "type_definition/integration/inferred"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "type_definition/type_definition.pony",
      [ _TypeDefinitionChecker(
          35,
          4,
          [("type_definition.pony", (21, 0), (23, 8))])])

class \nodoc\ iso _TypeDefinitionUnionIntegrationTest is UnitTest
  """
  Cursor on `both` and on `other` in `with_union()` (lines 43 and 44, col 4).
  type_definition.pony layout (0-indexed lines/cols):
    line 21:  class _TypeDefTarget          target declaration (21,0)-(23,8)
    line 39:    fun with_union(
    line 40:      both: (_TypeDefTarget ref | _TypeDefTarget box),
    line 41:      other: (_TypeDefTarget | _TypeDefUser))
    line 43:      both                               both at (43,4)
    line 44:      other                              other at (44,4)

  Expects type definition at class _TypeDefTarget (21,0)-(23,8) for `both`,
  whose members have one definition, and an empty result for `other`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "type_definition/integration/union"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "type_definition/type_definition.pony",
      [ _TypeDefinitionChecker(
          43,
          4,
          [("type_definition.pony", (21, 0), (23, 8))])
        _TypeDefinitionChecker(44, 4, [])])

class \nodoc\ iso _TypeDefinitionNarrowedTypeParamTest is UnitTest
  """
  The type of a variable in an `iftype` is a type parameter. Its definition is
  the declaration, and not all the code up to the `iftype`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "type_definition/integration/narrowed_type_param"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "type_definition/_narrowed_type_param.pony",
      [ // `text`, and then `item`
        _TypeDefinitionChecker(
          3, 10, [("_narrowed_type_param.pony", (0, 23), (0, 40))])
        _TypeDefinitionChecker(
          3, 20, [("_narrowed_type_param.pony", (0, 23), (0, 40))]) ])

class val _TypeDefinitionChecker
  let _line: I64
  let _character: I64
  let _expected: Array[DefinitionExpectation] val

  new val create(
    line': I64,
    character': I64,
    expected: Array[DefinitionExpectation] val)
  =>
    _line = line'
    _character = character'
    _expected = expected

  fun lsp_method(): String =>
    Methods.text_document().type_definition()

  fun lsp_params(): (None | JSONObject) =>
    JSONObject.update(
      "position",
      JSONObject.update("line", _line).update("character", _character))

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    var ok =
      h.assert_eq[USize](
        _expected.size(),
        try JSONNav(res.result).size()? else 0 end,
        "Wrong number of type definitions")
    for (i, loc) in _expected.pairs() do
      (let file_suffix, let start_pos, let end_pos) = loc
      (let exp_start_line, let exp_start_char) = start_pos
      (let exp_end_line, let exp_end_char) = end_pos
      try
        let nav = JSONNav(res.result)(i)
        let uri = nav("uri").as_string()?
        let got_start_line = nav("range")("start")("line").as_i64()?
        let got_start_char = nav("range")("start")("character").as_i64()?
        let got_end_line = nav("range")("end")("line").as_i64()?
        let got_end_char = nav("range")("end")("character").as_i64()?
        ok = h.assert_true(
          uri.contains(file_suffix),
          "Expected URI containing '" + file_suffix + "', got: " + uri) and ok
        ok = h.assert_eq[I64](exp_start_line, got_start_line) and ok
        ok = h.assert_eq[I64](exp_start_char, got_start_char) and ok
        ok = h.assert_eq[I64](exp_end_line, got_end_line) and ok
        ok = h.assert_eq[I64](exp_end_char, got_end_char) and ok
      else
        ok = false
        h.log(
          "TypeDefinition [" + i.string() +
          "] returned null or invalid, expected (" +
          file_suffix + ":" + exp_start_line.string() +
          ":" + exp_start_char.string() + ")")
      end
    end
    ok
