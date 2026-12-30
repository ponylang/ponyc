use ".."
use "pony_test"
use "files"
use "json"
use "collections"

primitive \nodoc\ _DefinitionIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_DefinitionClassIntegrationTest.create(server))
    test(_DefinitionThisIntegrationTest.create(server))
    test(_DefinitionKeywordsIntegrationTest.create(server))
    test(_DefinitionTraitIntegrationTest.create(server))
    test(_DefinitionUnionIntegrationTest.create(server))
    test(_DefinitionCrossFileIntegrationTest.create(server))
    test(_DefinitionGenericsIntegrationTest.create(server))
    test(_DefinitionTupleIntegrationTest.create(server))
    test(_DefinitionTypeAliasIntegrationTest.create(server))
    test(_DefinitionLastEntityBarePrimTest.create(server))
    test(_DefinitionNarrowedTypeParamTest.create(server))
    test(_DefinitionInheritedTypeParamTest.create(server))
    test(_DefinitionCapabilitySetTest.create(server))

class \nodoc\ iso _DefinitionClassIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/class"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_class.pony",
      [ // field usages → field declaration
        _DefinitionChecker(7, 4, [("_class.pony", (4, 2), (4, 17))])
        _DefinitionChecker(10, 4, [("_class.pony", (4, 2), (4, 17))])
        // parameter usage → parameter declaration (line 6, "v: U32" span)
        _DefinitionChecker(7, 13, [("_class.pony", (6, 13), (6, 19))])
        // method call → method declaration
        _DefinitionChecker(13, 9, [("_class.pony", (9, 2), (10, 10))])
        // no definition on docstring content
        _DefinitionChecker(1, 4, [])])

class \nodoc\ iso _DefinitionNarrowedTypeParamTest is UnitTest
  """
  In an `iftype`, the compiler has another version of the type parameter. Its
  definition is the declaration, and not all the code up to the `iftype`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/narrowed_type_param"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_narrowed_type_param.pony",
      [ // outside of an `iftype`
        _DefinitionChecker(
          1, 20, [("_narrowed_type_param.pony", (0, 25), (0, 42))])
        // the condition of an `iftype`, and in it
        _DefinitionChecker(
          5, 11, [("_narrowed_type_param.pony", (0, 25), (0, 42))])
        _DefinitionChecker(
          6, 16, [("_narrowed_type_param.pony", (0, 25), (0, 42))])
        _DefinitionChecker(
          7, 13, [("_narrowed_type_param.pony", (0, 25), (0, 42))])
        _DefinitionChecker(
          8, 19, [("_narrowed_type_param.pony", (0, 25), (0, 42))])
        // a guard, and the parameter of its method
        _DefinitionChecker(
          12, 42, [("_narrowed_type_param.pony", (12, 14), (12, 24))])
        _DefinitionChecker(
          12, 32, [("_narrowed_type_param.pony", (12, 14), (12, 24))])
        // a lambda in a method with a guard
        _DefinitionChecker(
          13, 23, [("_narrowed_type_param.pony", (12, 14), (12, 24))]) ])

class \nodoc\ iso _DefinitionInheritedTypeParamTest is UnitTest
  """
  The type that inherits the method is written before the trait. Its copy of the
  method has the same positions, but other types in the constraints.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/inherited_type_param"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_inherited_type_param.pony",
      [ _DefinitionChecker(
          3, 39, [("_inherited_type_param.pony", (3, 8), (3, 12))])
        _DefinitionChecker(
          3, 45, [("_inherited_type_param.pony", (3, 14), (3, 34))]) ])

class \nodoc\ iso _DefinitionThisIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/this"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_class.pony",
      [ // `this` in method body → enclosing class declaration
        _DefinitionChecker(13, 4, [("_class.pony", (0, 0), (13, 14))])])

class \nodoc\ iso _DefinitionKeywordsIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/keywords"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_class.pony",
      [ // `class` keyword in a declaration → no definition
        _DefinitionChecker(0, 0, [])
        // `new` keyword in a constructor declaration → no definition
        _DefinitionChecker(6, 2, [])
        // `fun` keyword in a method declaration → no definition
        _DefinitionChecker(9, 2, [])
        // `:` type annotation separator → no definition
        _DefinitionChecker(9, 11, [])])

class \nodoc\ iso _DefinitionTraitIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/trait"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_trait.pony",
      [ // call via trait-typed receiver → trait method declaration (line 7)
        _DefinitionChecker(50, 6, [("_trait.pony", (7, 2), (7, 25))])])

class \nodoc\ iso _DefinitionUnionIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/union"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_trait.pony",
      [ // call via union-typed receiver → one definition per union member
        // _DefLeft.shared (line 29) and _DefRight.shared (line 35)
        _DefinitionChecker(
          53,
          6,
          [ ("_trait.pony", (29, 2), (29, 24))
            ("_trait.pony", (35, 2), (35, 24))])
        // call via open union returning `this->_DefLeft ref` → both `item`
        // declarations, and chained `.shared()` → `_DefLeft.shared`
        _DefinitionChecker(
          68,
          38,
          [ ("_trait.pony", (57, 2), (57, 42))
            ("_trait.pony", (62, 2), (62, 42))])
        _DefinitionChecker(
          68,
          45,
          [("_trait.pony", (29, 2), (29, 24))])])

class \nodoc\ iso _DefinitionCrossFileIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/cross_file"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_cross_usage.pony",
      [ // type reference in parameter → class declaration in other file
        _DefinitionChecker(13, 16, [("_cross_target.pony", (0, 0), (13, 21))])
        // method call → method declaration in other file (line 13)
        _DefinitionChecker(
          14,
          8,
          [("_cross_target.pony", (13, 2), (13, 21))])])

class \nodoc\ iso _DefinitionGenericsIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/generics"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_generics.pony",
      [ // `T` in return type → type parameter declaration in method header
        _DefinitionChecker(
          19,
          22,
          [("_generics.pony", (19, 12), (19, 13))])])

class \nodoc\ iso _DefinitionTupleIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/tuple"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_tuple.pony",
      [ // `_1` tuple element access → `let pair` declaration
        _DefinitionChecker(16, 9, [("_tuple.pony", (15, 4), (15, 27))])])

class \nodoc\ iso _DefinitionTypeAliasIntegrationTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/type_alias"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_type_alias.pony",
      [ // `_TaMap` type alias in `_TaMap[_TaKey, _TaValue]` → alias decl
        _DefinitionChecker(
          20,
          13,
          [("_type_alias.pony", (9, 0), (9, 33))])
        // `_TaKey` type arg → primitive declaration
        _DefinitionChecker(
          20,
          20,
          [("_type_alias.pony", (2, 0), (2, 16))])
        // `_TaValue` type arg → primitive declaration
        _DefinitionChecker(
          20,
          28,
          [("_type_alias.pony", (4, 0), (4, 18))])
        // `_TaAlias` usage → type alias declaration (line 0)
        _DefinitionChecker(
          21,
          20,
          [("_type_alias.pony", (0, 0), (0, 19))])])

class \nodoc\ iso _DefinitionLastEntityBarePrimTest is UnitTest
  """
  goto_definition from the return-type annotation `_DefLastBarePrim` on line 1.
  The cursor is on a `tk_nominal` in the return type, so `DefinitionResolver`
  resolves directly to the `tk_primitive` entity node. `SiblingBound(node)`
  returns `None` for this last entity, so `ASTClampedRange` runs without a
  `max_pos` cap. This test guards against synthesized-constructor tokens
  inflating the range end past the identifier when there is no next sibling.

  _bare_prim.pony layout (0-indexed):
    line 0: class _DefUsesBarePrim
    line 1:   fun get(): _DefLastBarePrim =>
    line 2:     _DefLastBarePrim
    line 3: (blank)
    line 4: primitive _DefLastBarePrim

  Cursor at (1, 13) — `_DefLastBarePrim` as a return type. Expected definition
  range: (4, 0)-(4, 26), the full `primitive _DefLastBarePrim` declaration.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/last_entity_bare_prim"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_bare_prim.pony",
      [ _DefinitionChecker(1, 13, [("_bare_prim.pony", (4, 0), (4, 26))])])

class \nodoc\ iso _DefinitionCapabilitySetTest is UnitTest
  """
  A capability set without a type has no definition to go to. The compiler
  stores it as a type of its own, in `builtin`.

  The positions are in the first line of _capability_sets.pony.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "definition/integration/capability_set"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "definition/_capability_sets.pony",
      [ // `#send` as the whole constraint, and the `,` after it
        _DefinitionChecker(0, 18, [])
        _DefinitionChecker(0, 23, [])
        // `#share` in an intersection
        _DefinitionChecker(0, 48, [])
        // The types beside a set still have one.
        _DefinitionChecker(
          0, 29, [("_capability_sets.pony", (3, 0), (3, 17))])
        _DefinitionChecker(
          0, 60, [("_capability_sets.pony", (3, 0), (3, 17))])])

type DefinitionExpectation is (String val, (I64, I64), (I64, I64))

class val _DefinitionChecker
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
    Methods.text_document().definition()

  fun lsp_params(): (None | JSONObject) =>
    JSONObject.update(
      "position",
      JSONObject.update("line", _line).update("character", _character))

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    var ok =
      h.assert_eq[USize](
        _expected.size(),
        try JSONNav(res.result).size()? else 0 end,
        "Wrong number of definitions")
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
          "Definition [" + i.string() +
          "] returned null or invalid, expected (" +
          file_suffix + ":" + exp_start_line.string() +
          ":" + exp_start_char.string() + ")")
      end
    end
    ok
