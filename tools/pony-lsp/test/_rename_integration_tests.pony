use ".."
use "pony_test"
use "files"
use "json"
use "collections"

primitive \nodoc\ _RenameIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_RenameFieldTest.create(server))
    test(_RenameFieldFromRefTest.create(server))
    test(_RenameMethodTest.create(server))
    test(_RenameMethodFromCallTest.create(server))
    test(_RenameClassTest.create(server))
    test(_RenameLiteralTest.create(server))
    test(_RenameStdlibTest.create(server))
    test(_RenameMissingNameTest.create(server))
    test(_RenameClassFromRefTest.create(server))
    test(_RenameParamTest.create(server))
    test(_RenameLocalVarTest.create(server))
    test(_RenameClassTypeParamTest.create(server))
    test(_RenameClassTypeParamFromRefTest.create(server))
    test(_RenameFunTypeParamTest.create(server))
    test(_RenameFunTypeParamFromRefTest.create(server))
    test(_RenameInvalidNameTest.create(server))
    test(_RenameActorBeTest.create(server))
    test(_RenameActorBeFromCallTest.create(server))
    test(_RenameSingleOccurrenceTest.create(server))
    test(_PrepareRenameFieldTest.create(server))
    test(_PrepareRenameLiteralTest.create(server))
    test(_PrepareRenameStdlibTest.create(server))
    test(_RenameTypeParamInNarrowedLiteralTest.create(server))
    test(_RenameIftypeAliasTest.create(server))
    test(_RenameSpecializedMethodTest.create(server))
    test(_RenameReplacedVersionTest.create(server))
    test(_RenameSplitVersionsTest.create(server))
    test(_RenameOverridesTest.create(server))
    test(_RenameOverridingKindsTest.create(server))
    test(_RenameOverridesInOtherPackageTest.create(server))
    test(_RenameOverridesErrorTest.create(server))
    test(_RenameSharedCallTest.create(server))
    test(_RenameNextToCompilerCodeTest.create(server))
    test(_RenameUnnamedCallsTest.create(server))
    test(_RenameBindingsTest.create(server))
    test(_RenameCapturesTest.create(server))
    test(_RenameReceiverTest.create(server))
    test(_RenamePartialTest.create(server))
    test(_RenameSelectedTest.create(server))
    test(_RenameInferredTest.create(server))
    test(_RenameQualifiedTest.create(server))

class \nodoc\ iso _RenameFieldTest is UnitTest
  """
  Rename `_value` from its declaration (line 16, col 6).
  renameable.pony layout (0-indexed lines/cols):
    line  0:  class Renameable
    line  1:    \"\"\"  (docstring start)
    ...
    line 15:    \"\"\"  (docstring end)
    line 16:    var _value: U32 = 0          _value at (16,6)-(16,12)
    line 19:      _value = v               _value at (19,4)-(19,10)
    line 22:      _value                   _value at (22,4)-(22,10)
    line 25:    let result: U32 = x + _value  _value at (25,26)-(25,32)

  Expects 4 edits in renameable.pony: declaration + 3 uses.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/field"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [ _RenameChecker(
          16,
          6,
          "new_value",
          [ ("renameable.pony", 16, 6, 16, 12)
            ("renameable.pony", 19, 4, 19, 10)
            ("renameable.pony", 22, 4, 22, 10)
            ("renameable.pony", 25, 26, 25, 32)])])

class \nodoc\ iso _RenameFieldFromRefTest is UnitTest
  """
  Rename `_value` from a use site (line 19, col 4) rather than the declaration.
  Should produce the same 4 edits as _RenameFieldTest.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/field_from_ref"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [ _RenameChecker(
          19,
          4,
          "new_value",
          [ ("renameable.pony", 16, 6, 16, 12)
            ("renameable.pony", 19, 4, 19, 10)
            ("renameable.pony", 22, 4, 22, 10)
            ("renameable.pony", 25, 26, 25, 32)])])

class \nodoc\ iso _RenameMethodTest is UnitTest
  """
  Rename `get_value` from its declaration (line 21, col 6).
  renameable.pony:
    line 21:  fun get_value(): U32 =>   get_value at (21,6)-(21,15)
  rename_user.pony:
    line 13:    r.get_value()            get_value at (13,6)-(13,15)

  Expects 1 edit in renameable.pony and 1 in rename_user.pony.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/method"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [ _RenameChecker(
          21,
          6,
          "fetch_value",
          [ ("renameable.pony", 21, 6, 21, 15)
            ("rename_user.pony", 13, 6, 13, 15)])])

class \nodoc\ iso _RenameMethodFromCallTest is UnitTest
  """
  Rename `get_value` from its call site in rename_user.pony (line 13, col 6)
  rather than the declaration. Should produce the same 2 edits as
  _RenameMethodTest.
  rename_user.pony:
    line 13:    r.get_value()   get_value at (13,6)-(13,15)
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/method_from_call"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/rename_user.pony",
      [ _RenameChecker(
          13,
          6,
          "fetch_value",
          [ ("renameable.pony", 21, 6, 21, 15)
            ("rename_user.pony", 13, 6, 13, 15)])])

class \nodoc\ iso _RenameClassTest is UnitTest
  """
  Rename `Renameable` from its declaration (line 0, col 6).
  renameable.pony:
    line 0:  class Renameable   Renameable at (0,6)-(0,16)
  rename_user.pony:
    line 12:  fun use_it(r: Renameable): U32 =>
                              Renameable at (12,16)-(12,26)

  Expects 1 edit in renameable.pony and 1 in rename_user.pony.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/class"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [ _RenameChecker(
          0,
          6,
          "RenameTarget",
          [ ("renameable.pony", 0, 6, 0, 16)
            ("rename_user.pony", 12, 16, 12, 26)])])

class \nodoc\ iso _RenameLiteralTest is UnitTest
  """
  Rename a literal (`0` at line 16, col 20 of renameable.pony). The server
  should return an error response — literals have no referenceable identity.
  renameable.pony:
    line 16:  var _value: U32 = 0   literal 0 at (16,20)
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/literal_error"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [_RenameErrorChecker(16, 20, "new_name", ErrorCodes.request_failed())])

class \nodoc\ iso _RenameStdlibTest is UnitTest
  """
  Rename `U32` (a stdlib type) at line 16, col 14 of renameable.pony. The
  server should return an error response — stdlib symbols are defined outside
  the workspace.
  renameable.pony:
    line 16:  var _value: U32 = 0   U32 at (16,14)
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/stdlib_error"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [_RenameErrorChecker(16, 14, "MyU32", ErrorCodes.request_failed())])

class \nodoc\ iso _RenameMissingNameTest is UnitTest
  """
  Send a rename request with no `newName` parameter. The server should return
  an invalid_params error response.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/missing_name_error"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [_RenameErrorChecker(16, 6, None, ErrorCodes.invalid_params())])

class \nodoc\ iso _RenameInvalidNameTest is UnitTest
  """
  Send a rename request with a newName that is not a valid Pony identifier
  (`"hello world"` contains a space). The server should return an
  invalid_params error response.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/invalid_name_error"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [ _RenameErrorChecker(16, 6, "hello world", ErrorCodes.invalid_params())])

class \nodoc\ iso _RenameClassFromRefTest is UnitTest
  """
  Rename `Renameable` from a use site in rename_user.pony (line 12, col 16)
  rather than the declaration. Should produce the same 2 edits as
  _RenameClassTest.
  rename_user.pony:
    line 12:  fun use_it(r: Renameable): U32 =>
                              Renameable at (12,16)-(12,26)
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/class_from_ref"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/rename_user.pony",
      [ _RenameChecker(
          12,
          16,
          "RenameTarget",
          [ ("renameable.pony", 0, 6, 0, 16)
            ("rename_user.pony", 12, 16, 12, 26)])])

class \nodoc\ iso _RenameParamTest is UnitTest
  """
  Rename the constructor parameter `v` from its declaration (line 18, col 13).
  renameable.pony layout (0-indexed lines/cols):
    line 18:  new create(v: U32) =>   v at (18,13)-(18,14)
    line 19:    _value = v            v at (19,13)-(19,14)

  Expects 2 edits in renameable.pony.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/param"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [ _RenameChecker(
          18,
          13,
          "val",
          [ ("renameable.pony", 18, 13, 18, 14)
            ("renameable.pony", 19, 13, 19, 14)])])

class \nodoc\ iso _RenameLocalVarTest is UnitTest
  """
  Rename the local variable `result` in `compute` from its declaration
  (line 25, col 8). renameable.pony layout (0-indexed lines/cols):
    line 24:  fun compute(x: U32): U32 =>
    line 25:    let result: U32 = x + _value   result at (25,8)-(25,14)
    line 26:    result                         result at (26,4)-(26,10)

  Expects 2 edits in renameable.pony.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/local_var"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [ _RenameChecker(
          25,
          8,
          "value",
          [ ("renameable.pony", 25, 8, 25, 14)
            ("renameable.pony", 26, 4, 26, 10)])])

class \nodoc\ iso _RenameClassTypeParamTest is UnitTest
  """
  Rename the class-level type parameter `A` from its declaration (line 0,
  col 15). generics.pony layout (0-indexed lines/cols):
    line  0:  class Generics[A: Any val]   A at (0,15)-(0,16)
    line 13:    var _item: A               A at (13,13)-(13,14)
    line 15:    new create(item: A) =>     A at (15,19)-(15,20)
    line 18:    fun get(): A =>            A at (18,13)-(18,14)

  Expects 4 edits in generics.pony.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/class_type_param"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/generics.pony",
      [ _RenameChecker(
          0,
          15,
          "Item",
          [ ("generics.pony", 0, 15, 0, 16)
            ("generics.pony", 13, 13, 13, 14)
            ("generics.pony", 15, 19, 15, 20)
            ("generics.pony", 18, 13, 18, 14)])])

class \nodoc\ iso _RenameClassTypeParamFromRefTest is UnitTest
  """
  Rename the class-level type parameter `A` from a use site (line 13, col 13)
  rather than the declaration. Should produce the same 4 edits as
  _RenameClassTypeParamTest.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/class_type_param_from_ref"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/generics.pony",
      [ _RenameChecker(
          13,
          13,
          "Item",
          [ ("generics.pony", 0, 15, 0, 16)
            ("generics.pony", 13, 13, 13, 14)
            ("generics.pony", 15, 19, 15, 20)
            ("generics.pony", 18, 13, 18, 14)])])

class \nodoc\ iso _RenameFunTypeParamTest is UnitTest
  """
  Rename the function-level type parameter `B` in `transform` from its
  declaration (line 21, col 16). generics.pony layout (0-indexed):
    line 21:  fun transform[B: Any val](item: B): B =>
      B declaration at (21,16)-(21,17)
      B param type  at (21,34)-(21,35)
      B return type at (21,38)-(21,39)

  Expects 3 edits in generics.pony.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/fun_type_param"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/generics.pony",
      [ _RenameChecker(
          21,
          16,
          "Elem",
          [ ("generics.pony", 21, 16, 21, 17)
            ("generics.pony", 21, 34, 21, 35)
            ("generics.pony", 21, 38, 21, 39)])])

class \nodoc\ iso _RenameFunTypeParamFromRefTest is UnitTest
  """
  Rename the function-level type parameter `B` from its return-type position
  (line 21, col 38) rather than the declaration. Should produce the same 3
  edits as _RenameFunTypeParamTest.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/fun_type_param_from_ref"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/generics.pony",
      [ _RenameChecker(
          21,
          38,
          "Elem",
          [ ("generics.pony", 21, 16, 21, 17)
            ("generics.pony", 21, 34, 21, 35)
            ("generics.pony", 21, 38, 21, 39)])])

class \nodoc\ iso _RenameActorBeTest is UnitTest
  """
  Rename `work` from its declaration (line 12, col 5).
  actor.pony layout (0-indexed lines/cols):
    line 12:  be work(value: U32) =>   work at (12,5)-(12,9)
    line 20:    a.work(0)              work at (20,6)-(20,10)

  Expects 2 edits in actor.pony: declaration + call.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/actor_be"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/actor.pony",
      [ _RenameChecker(
          12,
          5,
          "process",
          [ ("actor.pony", 12, 5, 12, 9)
            ("actor.pony", 20, 6, 20, 10)])])

class \nodoc\ iso _RenameActorBeFromCallTest is UnitTest
  """
  Rename `work` from its call site (line 20, col 6) rather than the
  declaration. Should produce the same 2 edits as _RenameActorBeTest.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/actor_be_from_call"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/actor.pony",
      [ _RenameChecker(
          20,
          6,
          "process",
          [ ("actor.pony", 12, 5, 12, 9)
            ("actor.pony", 20, 6, 20, 10)])])

class \nodoc\ iso _RenameSingleOccurrenceTest is UnitTest
  """
  Rename `_tag_only` from its declaration (line 10, col 6). The field is
  never referenced anywhere, so the server should return exactly 1 edit.
  actor.pony layout (0-indexed lines/cols):
    line 10:  var _tag_only: U32 = 0   _tag_only at (10,6)-(10,15)

  Expects 1 edit in actor.pony: only the declaration.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/single_occurrence"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/actor.pony",
      [ _RenameChecker(
          10,
          6,
          "_only",
          [ ("actor.pony", 10, 6, 10, 15)])])

class \nodoc\ iso _RenameTypeParamInNarrowedLiteralTest is UnitTest
  """
  A type parameter in a lambda and in an object literal, both in the body of an
  `iftype` that narrows it, and in a lambda in a trait's method that a class
  inherits. Find references, highlight and definition use the same rule.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/type_param_in_narrowed_literal"

  fun apply(h: TestHelper) =>
    let uses: Array[(String, I64, I64, I64, I64)] val =
      [ ("narrowed.pony", 0, 21, 0, 22)
        ("narrowed.pony", 1, 19, 1, 20)
        ("narrowed.pony", 2, 11, 2, 12)
        ("narrowed.pony", 3, 20, 3, 21)
        ("narrowed.pony", 3, 24, 3, 25)
        ("narrowed.pony", 6, 19, 6, 20)
        ("narrowed.pony", 7, 19, 7, 20) ]
    let inherited: Array[(String, I64, I64, I64, I64)] val =
      [ ("narrowed.pony", 11, 26, 11, 27)
        ("narrowed.pony", 12, 19, 12, 20)
        ("narrowed.pony", 13, 11, 13, 12)
        ("narrowed.pony", 14, 20, 14, 21)
        ("narrowed.pony", 14, 24, 14, 25) ]
    let declaration: Array[DefinitionExpectation] val =
      [("narrowed.pony", (0, 21), (0, 38))]
    _RunLspChecks(
      h,
      _server,
      "rename/narrowed.pony",
      [ _RenameChecker(0, 21, "Item", uses)
        _RenameChecker(3, 20, "Item", uses)
        _RenameChecker(3, 24, "Item", uses)
        _RenameChecker(6, 19, "Item", uses)
        _RenameChecker(7, 19, "Item", uses)
        _RefsChecker(0, 21, uses where include_declaration = true)
        _RefsChecker(3, 20, uses where include_declaration = true)
        _DefinitionChecker(3, 20, declaration)
        _DefinitionChecker(3, 24, declaration)
        _DefinitionChecker(6, 19, declaration)
        _DefinitionChecker(7, 19, declaration)
        _DocHighlightChecker(
          3,
          20,
            [ (0, 21, 0, 22, 1)
              (1, 19, 1, 20, 1)
              (2, 11, 2, 12, 1)
              (3, 20, 3, 21, 1)
              (3, 24, 3, 25, 1)
              (6, 19, 6, 20, 1)
              (7, 19, 7, 20, 1) ])
        _RenameChecker(11, 26, "Item", inherited)
        _RenameChecker(14, 20, "Item", inherited)
        _DefinitionChecker(
          14, 20, [("narrowed.pony", (11, 26), (11, 43))]) ])

class \nodoc\ iso _RenameIftypeAliasTest is UnitTest
  """
  The compiler replaces a type alias in the subject of an `iftype` with the type
  parameter that it stands for, and one on the right side with its tuple. Those
  aren't in the source.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/type_alias_in_iftype"

  fun apply(h: TestHelper) =>
    let file = "iftype_alias.pony"
    let param: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 2, 24, 2, 25)
        (file, 3, 19, 3, 20)
        (file, 4, 26, 4, 27)
        (file, 8, 20, 8, 21)
        (file, 8, 45, 8, 46)
        (file, 11, 20, 11, 21) ]
    let type_alias: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 0, 5, 0, 19)
        (file, 4, 11, 4, 25)
        (file, 8, 30, 8, 44)
        (file, 47, 11, 47, 25) ]
    let second: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 16, 36, 16, 37)
        (file, 17, 19, 17, 20)
        (file, 18, 31, 18, 32)
        (file, 22, 20, 22, 21)
        (file, 22, 50, 22, 51)
        (file, 25, 20, 25, 21) ]
    let pair_alias: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 14, 5, 14, 21)
        (file, 18, 11, 18, 27)
        (file, 22, 30, 22, 46) ]
    let right: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 30, 36, 30, 37)
        (file, 31, 19, 31, 20)
        (file, 32, 15, 32, 16)
        (file, 32, 38, 32, 39)
        (file, 36, 20, 36, 21)
        (file, 36, 34, 36, 35)
        (file, 36, 57, 36, 58)
        (file, 39, 20, 39, 21) ]
    let right_alias: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 28, 5, 28, 21)
        (file, 32, 21, 32, 37)
        (file, 36, 40, 36, 56) ]
    _RunLspChecks(
      h,
      _server,
      "rename/iftype_alias.pony",
      [ _RenameChecker(2, 24, "Item", param)
        _RenameChecker(4, 26, "Item", param)
        _RenameChecker(8, 45, "Item", param)
        _RenameChecker(0, 5, "Other", type_alias)
        _RenameChecker(4, 11, "Other", type_alias)
        _RenameChecker(8, 30, "Other", type_alias)
        _DefinitionChecker(4, 11, [(file, (0, 0), (0, 37))])
        _DefinitionChecker(8, 30, [(file, (0, 0), (0, 37))])
        _DefinitionChecker(4, 26, [(file, (2, 24), (2, 34))])
        _DefinitionChecker(8, 45, [(file, (2, 24), (2, 34))])
        _HoverChecker(8, 6, ["iftype RenameIftypeId[A] <: String val"])
        _RenameChecker(18, 31, "Item", second)
        _RenameChecker(22, 50, "Item", second)
        _RenameChecker(18, 11, "Other", pair_alias)
        _RenameChecker(22, 30, "Other", pair_alias)
        _HoverChecker(
          22,
          6,
          ["iftype RenameIftypePair[A, B] <: (U8 val, String val)"])
        _RenameChecker(32, 15, "Item", right)
        _RenameChecker(32, 38, "Item", right)
        _RenameChecker(36, 57, "Item", right)
        _RenameChecker(32, 21, "Other", right_alias)
        _RenameChecker(36, 40, "Other", right_alias)
        _DefinitionChecker(32, 21, [(file, (28, 0), (28, 53))])
        _DefinitionChecker(36, 57, [(file, (30, 36), (30, 46))])
        _HoverChecker(36, 6, ["iftype (A, B) <: RenameIftypeWant[B]"])
        _RenameChecker(
          47,
          32,
          "Other",
          [ (file, 42, 6, 42, 23)
            (file, 47, 32, 47, 49) ])
        _DefinitionChecker(47, 32, [(file, (42, 0), (43, 24))]) ])

class \nodoc\ iso _RenameSpecializedMethodTest is UnitTest
  """
  The versions of a specialized method are one method, wherever the cursor is.
  A type that inherits a method has a copy of it, and for `part` in
  `RenameInherits`, only of the version for `U8`. The declarations in the trait
  belong to both. Find references, highlight and definition use the same rule.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/specialized_method"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/specialized.pony",
      [ _RenameChecker(
          5,
          4,
          "new_part",
          [ ("specialized.pony", 1, 6, 1, 10)
            ("specialized.pony", 5, 4, 5, 8)
            ("specialized.pony", 7, 6, 7, 10)
            ("specialized.pony", 12, 4, 12, 8)
            ("specialized.pony", 16, 4, 16, 8) ])
        _RenameChecker(
          1,
          6,
          "new_part",
          [ ("specialized.pony", 1, 6, 1, 10)
            ("specialized.pony", 5, 4, 5, 8)
            ("specialized.pony", 7, 6, 7, 10)
            ("specialized.pony", 12, 4, 12, 8)
            ("specialized.pony", 16, 4, 16, 8) ])
        _RenameChecker(
          7,
          6,
          "new_part",
          [ ("specialized.pony", 1, 6, 1, 10)
            ("specialized.pony", 5, 4, 5, 8)
            ("specialized.pony", 7, 6, 7, 10)
            ("specialized.pony", 12, 4, 12, 8)
            ("specialized.pony", 16, 4, 16, 8) ])
        _RenameChecker(
          12,
          4,
          "new_part",
          [ ("specialized.pony", 1, 6, 1, 10)
            ("specialized.pony", 5, 4, 5, 8)
            ("specialized.pony", 7, 6, 7, 10)
            ("specialized.pony", 12, 4, 12, 8)
            ("specialized.pony", 16, 4, 16, 8) ])
        _RenameChecker(
          16,
          4,
          "new_part",
          [ ("specialized.pony", 1, 6, 1, 10)
            ("specialized.pony", 5, 4, 5, 8)
            ("specialized.pony", 7, 6, 7, 10)
            ("specialized.pony", 12, 4, 12, 8)
            ("specialized.pony", 16, 4, 16, 8) ])
        _RenameChecker(
          4,
          6,
          "new_plain",
          [ ("specialized.pony", 4, 6, 4, 11)
            ("specialized.pony", 12, 13, 12, 18)
            ("specialized.pony", 16, 13, 16, 18) ])
        _RenameChecker(
          12,
          13,
          "new_plain",
          [ ("specialized.pony", 4, 6, 4, 11)
            ("specialized.pony", 12, 13, 12, 18)
            ("specialized.pony", 16, 13, 16, 18) ])
        _RefsChecker(
          5,
          4,
          [ ("specialized.pony", 5, 4, 5, 8)
            ("specialized.pony", 12, 4, 12, 8)
            ("specialized.pony", 16, 4, 16, 8) ]
          where include_declaration = false)
        _DocHighlightChecker(
          12,
          4,
          [ (1, 6, 1, 10, 1)
            (5, 4, 5, 8, 2)
            (7, 6, 7, 10, 1)
            (12, 4, 12, 8, 2)
            (16, 4, 16, 8, 2) ])
        _DefinitionChecker(
          5,
          4,
          [ ("specialized.pony", (1, 2), (2, 5))
            ("specialized.pony", (7, 2), (8, 5)) ]) ])

class \nodoc\ iso _RenameReplacedVersionTest is UnitTest
  """
  `RenameOneVersion` has a version of its own and inherits the others. All of
  the versions have to have the same name, wherever the cursor is.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/replaced_version"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/specialized.pony",
      [ _RenameChecker(
          33,
          6,
          "choose",
          [ ("specialized.pony", 33, 6, 33, 10)
            ("specialized.pony", 34, 6, 34, 10)
            ("specialized.pony", 35, 6, 35, 10)
            ("specialized.pony", 38, 6, 38, 10)
            ("specialized.pony", 39, 21, 39, 25) ])
        _RenameChecker(
          38,
          6,
          "choose",
          [ ("specialized.pony", 33, 6, 33, 10)
            ("specialized.pony", 34, 6, 34, 10)
            ("specialized.pony", 35, 6, 35, 10)
            ("specialized.pony", 38, 6, 38, 10)
            ("specialized.pony", 39, 21, 39, 25) ])
        _RenameChecker(
          39,
          21,
          "choose",
          [ ("specialized.pony", 33, 6, 33, 10)
            ("specialized.pony", 34, 6, 34, 10)
            ("specialized.pony", 35, 6, 35, 10)
            ("specialized.pony", 38, 6, 38, 10)
            ("specialized.pony", 39, 21, 39, 25) ])
        _DocHighlightChecker(
          38,
          6,
          [ (33, 6, 33, 10, 1)
            (34, 6, 34, 10, 1)
            (35, 6, 35, 10, 1)
            (38, 6, 38, 10, 1)
            (39, 21, 39, 25, 2) ]) ])

class \nodoc\ iso _RenameSplitVersionsTest is UnitTest
  """
  `RenameSplitClass` has a version of `kind` and of `size`, and it inherits the
  others from a trait in another file. The code of its versions belongs to the
  file it is written in, and all versions have to have the same name.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/split_versions"

  fun apply(h: TestHelper) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let split_class = "rename/split_class.pony"
    let kind: Array[(String, I64, I64, I64, I64)] val =
      [ ("split_trait.pony", 1, 6, 1, 10)
        ("split_class.pony", 2, 4, 2, 8)
        ("split_class.pony", 6, 6, 6, 10) ]
    let size: Array[(String, I64, I64, I64, I64)] val =
      [ ("split_trait.pony", 2, 6, 2, 10)
        ("split_trait.pony", 3, 6, 3, 10)
        ("split_class.pony", 4, 6, 4, 10) ]
    _RunLspChecks(
      h,
      _server,
      split_class,
      [ _RenameChecker(
          11,
          6,
          "octet",
          [ ("split_class.pony", 7, 38, 7, 42)
            ("split_class.pony", 11, 6, 11, 10) ])
        _RenameChecker(6, 6, "sort", kind)
        _RenameChecker(2, 4, "sort", kind)
        _RenameChecker(4, 6, "length", size)
        _RefsChecker(
          11,
          6,
          [("split_class.pony", 7, 38, 7, 42)]
          where include_declaration = false)
        _DocHighlightChecker(
          11,
          6,
          [ (7, 38, 7, 42, 2)
            (11, 6, 11, 10, 1) ])
        _DocHighlightChecker(
          6,
          6,
          [ (2, 4, 2, 8, 2)
            (6, 6, 6, 10, 1) ])
        _CHierCallsChecker(
          Methods.call_hierarchy().incoming_calls(),
          "from",
          Uris.from_path(Path.join(workspace_dir, split_class)),
          (11, 6),
          [ _CHierExpected(
              _CHierItem(
                "kind",
                6,
                "RenameSplitClass",
                workspace_dir,
                split_class,
                (6, 6, 6, 10),
                (6, 2, 8, 14)),
              [(7, 38, 7, 42)]) ])
        _FoldingRangeChecker(
          [ (0, 8)     // class RenameSplitClass
            (1, 2)     // call_kind
            (6, 8)     // kind
            (10, 11) ]) ]) // primitive RenameSplitNames
    _RunLspChecks(
      h,
      _server,
      "rename/split_trait.pony",
      [ _RenameChecker(1, 6, "sort", kind)
        _RenameChecker(2, 6, "length", size)
        _RenameChecker(3, 6, "length", size) ])

class \nodoc\ iso _RenameOverridesTest is UnitTest
  """
  A method, the methods that override it and those that it overrides are renamed
  together, wherever the cursor is. That includes two methods that don't
  override each other, if one type gets both. A method with the same name in an
  unrelated class stays as it is.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/overrides"

  fun apply(h: TestHelper) =>
    let all: Array[(String, I64, I64, I64, I64)] val =
      [ ("overrides.pony", 3, 6, 3, 11)
        ("overrides.pony", 6, 6, 6, 11)
        ("overrides.pony", 11, 6, 11, 11)
        ("overrides.pony", 14, 6, 14, 11)
        ("overrides.pony", 19, 6, 19, 11)
        ("overrides.pony", 31, 12, 31, 17)
        ("overrides.pony", 33, 10, 33, 15)
        ("overrides.pony", 33, 44, 33, 49)
        ("overrides.pony", 33, 58, 33, 63) ]
    _RunLspChecks(
      h,
      _server,
      "rename/overrides.pony",
      [ _RenameChecker(3, 6, "label", all)
        _RenameChecker(6, 6, "label", all)
        _RenameChecker(11, 6, "label", all)
        _RenameChecker(14, 6, "label", all)
        _RenameChecker(19, 6, "label", all)
        _RenameChecker(31, 12, "label", all)
        _RenameChecker(33, 58, "label", all)
        _RenameChecker(
          22,
          6,
          "label",
          [ ("overrides.pony", 22, 6, 22, 11)
            ("overrides.pony", 33, 26, 33, 31) ]) ])

class \nodoc\ iso _RenameOverridingKindsTest is UnitTest
  """
  Behaviors, constructors, and methods of a generic trait are renamed with the
  ones that override them, also if the `is` names a type alias. A class that
  fits an interface without an `is` keeps its name.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/overriding_kinds"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/overrides.pony",
      [ _RenameChecker(
          53,
          5,
          "label",
          [ ("overrides.pony", 53, 5, 53, 9)
            ("overrides.pony", 62, 5, 62, 9) ])
        _RenameChecker(
          62,
          5,
          "label",
          [ ("overrides.pony", 53, 5, 53, 9)
            ("overrides.pony", 62, 5, 62, 9) ])
        _RenameChecker(
          56,
          10,
          "label",
          [ ("overrides.pony", 56, 10, 56, 14)
            ("overrides.pony", 65, 10, 65, 14) ])
        _RenameChecker(
          65,
          10,
          "label",
          [ ("overrides.pony", 56, 10, 56, 14)
            ("overrides.pony", 65, 10, 65, 14) ])
        _RenameChecker(
          57,
          6,
          "label",
          [ ("overrides.pony", 57, 6, 57, 10)
            ("overrides.pony", 66, 6, 66, 10) ])
        _RenameChecker(
          66,
          6,
          "label",
          [ ("overrides.pony", 57, 6, 57, 10)
            ("overrides.pony", 66, 6, 66, 10) ])
        _RenameChecker(
          47,
          6,
          "label",
          [ ("overrides.pony", 47, 6, 47, 12)
            ("overrides.pony", 67, 6, 67, 12) ])
        _RenameChecker(
          67,
          6,
          "label",
          [ ("overrides.pony", 47, 6, 47, 12)
            ("overrides.pony", 67, 6, 67, 12) ])
        _RenameChecker(
          50,
          6,
          "label",
          [ ("overrides.pony", 50, 6, 50, 12) ]) ])

class \nodoc\ iso _RenameOverridesInOtherPackageTest is UnitTest
  """
  The overridden method can be in another package of the workspace. A call on
  the trait starts from that method, and a method in this package overrides it.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/overrides_in_other_package"

  fun apply(h: TestHelper) =>
    let all: Array[(String, I64, I64, I64, I64)] val =
      [ ("overrides.pony", 25, 6, 25, 11)
        ("overrides.pony", 36, 10, 36, 15)
        ("other.pony", 7, 6, 7, 11) ]
    _RunLspChecks(
      h,
      _server,
      "rename/overrides.pony",
      [ _RenameChecker(25, 6, "label", all)
        _RenameChecker(36, 10, "label", all) ])

class \nodoc\ iso _RenameSharedCallTest is UnitTest
  """
  A call on a union can run a method of each member, so they are renamed
  together. That's an error if one of them is outside the workspace. A method
  with the same name in another class stays as it is.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/shared_call"

  fun apply(h: TestHelper) =>
    let all: Array[(String, I64, I64, I64, I64)] val =
      [ ("overrides.pony", 70, 6, 70, 10)
        ("overrides.pony", 73, 6, 73, 10)
        ("overrides.pony", 84, 28, 84, 32) ]
    let outside =
      "a method that has to have the same name is outside the workspace"
    _RunLspChecks(
      h,
      _server,
      "rename/overrides.pony",
      [ _RenameChecker(70, 6, "label", all)
        _RenameChecker(73, 6, "label", all)
        _RenameChecker(84, 28, "label", all)
        _RenameErrorChecker(
          77,
          6,
          "label",
          ErrorCodes.request_failed(),
          outside) ])

class \nodoc\ iso _RenameOverridesErrorTest is UnitTest
  """
  Nothing is renamed if one of the methods can't be: `string` overrides one in
  the standard library, and the compiler adds a `create` to `RenameMade`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/overrides_error"

  fun apply(h: TestHelper) =>
    let failed = ErrorCodes.request_failed()
    let outside =
      "a method that has to have the same name is outside the workspace"
    let added =
      "the compiler added a method that has to have the same name"
    _RunLspChecks(
      h,
      _server,
      "rename/overrides.pony",
      [ _RenameErrorChecker(39, 6, "label", failed, outside)
        _PrepareRenameErrorChecker(39, 6, failed)
        _RenameErrorChecker(42, 10, "make", failed, added)
        _PrepareRenameErrorChecker(42, 10, failed) ])

class \nodoc\ iso _RenameNextToCompilerCodeTest is UnitTest
  """
  The compiler adds a constructor to an object literal, at the position of its
  first member, which is a constructor too here. It also adds the type of a
  variable, at the position of the call that the variable gets its value from.
  Neither is renamed.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/next_to_compiler_code"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/specialized.pony",
      [ _RenameChecker(
          22, 12, "new_make", [("specialized.pony", 22, 12, 22, 16)])
        _RenameChecker(
          18,
          20,
          "NewType",
          [ ("specialized.pony", 18, 20, 18, 30)
            ("specialized.pony", 27, 20, 27, 30)
            ("specialized.pony", 27, 33, 27, 43)
            ("specialized.pony", 29, 18, 29, 28) ]) ])

class \nodoc\ iso _RenameUnnamedCallsTest is UnitTest
  """
  A constructor or a method can be called without its name. Rename only changes
  places that have the name in the source, and starts from the name at the
  cursor.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/unnamed_calls"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/unnamed_calls.pony",
      [ // The calls without the name stay as they are.
        _RenameChecker(
          2,
          6,
          "make",
          [ ("unnamed_calls.pony", 2, 6, 2, 12)
            ("unnamed_calls.pony", 14, 30, 14, 36) ])
        _RenameChecker(
          3,
          6,
          "plus",
          [ ("unnamed_calls.pony", 3, 6, 3, 9)
            ("unnamed_calls.pony", 27, 20, 27, 23) ])
        _RenameChecker(
          4,
          6,
          "call",
          [ ("unnamed_calls.pony", 4, 6, 4, 11) ])
        _RenameChecker(
          5,
          6,
          "more",
          [ ("unnamed_calls.pony", 5, 6, 5, 14) ])
        _RenameChecker(
          6,
          6,
          "following",
          [ ("unnamed_calls.pony", 6, 6, 6, 10)
            ("unnamed_calls.pony", 43, 52, 43, 56)
            ("unnamed_calls.pony", 44, 44, 44, 48) ])
        _RenameChecker(
          7,
          6,
          "close",
          [ ("unnamed_calls.pony", 7, 6, 7, 13)
            ("unnamed_calls.pony", 18, 15, 18, 22) ])
        // In `RenameUnnamed(1)`, the name is the one of the type.
        _RenameChecker(
          13,
          14,
          "NewName",
          [ ("unnamed_calls.pony", 0, 6, 0, 19)
            ("unnamed_calls.pony", 3, 16, 3, 29)
            ("unnamed_calls.pony", 13, 14, 13, 27)
            ("unnamed_calls.pony", 14, 16, 14, 29)
            ("unnamed_calls.pony", 17, 20, 17, 33)
            ("unnamed_calls.pony", 26, 23, 26, 36)
            ("unnamed_calls.pony", 43, 23, 43, 36)
            ("unnamed_calls.pony", 44, 19, 44, 32)
            ("unnamed_calls.pony", 49, 16, 49, 29)
            ("unnamed_calls.pony", 50, 12, 50, 25) ])
        _RenameChecker(
          17,
          20,
          "NewName",
          [ ("unnamed_calls.pony", 0, 6, 0, 19)
            ("unnamed_calls.pony", 3, 16, 3, 29)
            ("unnamed_calls.pony", 13, 14, 13, 27)
            ("unnamed_calls.pony", 14, 16, 14, 29)
            ("unnamed_calls.pony", 17, 20, 17, 33)
            ("unnamed_calls.pony", 26, 23, 26, 36)
            ("unnamed_calls.pony", 43, 23, 43, 36)
            ("unnamed_calls.pony", 44, 19, 44, 32)
            ("unnamed_calls.pony", 49, 16, 49, 29)
            ("unnamed_calls.pony", 50, 12, 50, 25) ])
        _PrepareRenameChecker(13, 14, 13, 14, 13, 27)
        // The compiler puts nodes of its own at the position of these names.
        _RenameChecker(
          14,
          8,
          "thing",
          [ ("unnamed_calls.pony", 14, 8, 14, 12)
            ("unnamed_calls.pony", 15, 6, 15, 10) ])
        _RenameChecker(
          17,
          9,
          "thing",
          [ ("unnamed_calls.pony", 17, 9, 17, 17)
            ("unnamed_calls.pony", 18, 6, 18, 14) ])
        _RenameChecker(
          44,
          9,
          "thing",
          [ ("unnamed_calls.pony", 44, 9, 44, 16)
            ("unnamed_calls.pony", 44, 36, 44, 43) ])
        _RenameChecker(
          45,
          8,
          "numbers",
          [ ("unnamed_calls.pony", 45, 8, 45, 12)
            ("unnamed_calls.pony", 46, 19, 46, 23)
            ("unnamed_calls.pony", 47, 18, 47, 22) ])
        _RenameChecker(
          46,
          8,
          "numbers",
          [ ("unnamed_calls.pony", 46, 8, 46, 16)
            ("unnamed_calls.pony", 48, 18, 48, 26) ])
        _RenameChecker(
          37,
          10,
          "match_",
          [ ("unnamed_calls.pony", 37, 10, 37, 15)
            ("unnamed_calls.pony", 37, 32, 37, 37) ])
        _RenameChecker(
          49,
          8,
          "last",
          [ ("unnamed_calls.pony", 49, 8, 49, 13)
            ("unnamed_calls.pony", 50, 4, 50, 9)
            ("unnamed_calls.pony", 51, 4, 51, 9) ])
        _RenameChecker(
          2,
          41,
          "number'",
          [ ("unnamed_calls.pony", 2, 13, 2, 19)
            ("unnamed_calls.pony", 2, 41, 2, 47) ])
        // The compiler adds `eq` to the primitive.
        _RenameErrorChecker(20, 26, "same", ErrorCodes.request_failed())
        _PrepareRenameErrorChecker(20, 26, ErrorCodes.request_failed())
        _RefsChecker(
          20,
          26,
          [ ("unnamed_calls.pony", 20, 26, 20, 28) ])
        // The partial application of a method of an object.
        _RenameChecker(
          27,
          20,
          "plus",
          [ ("unnamed_calls.pony", 3, 6, 3, 9)
            ("unnamed_calls.pony", 27, 20, 27, 23) ])
        // There is no name at an operator or a bracket.
        _RenameErrorChecker(23, 10, "plus", ErrorCodes.request_failed())
        _PrepareRenameErrorChecker(23, 10, ErrorCodes.request_failed())
        // References show what stands for the name.
        _RefsChecker(
          2,
          6,
          [ ("unnamed_calls.pony", 2, 6, 2, 12)
            ("unnamed_calls.pony", 13, 14, 13, 27)
            ("unnamed_calls.pony", 14, 30, 14, 36)
            ("unnamed_calls.pony", 17, 20, 17, 33)
            ("unnamed_calls.pony", 43, 23, 43, 36)
            ("unnamed_calls.pony", 44, 19, 44, 32)
            ("unnamed_calls.pony", 49, 16, 49, 29)
            ("unnamed_calls.pony", 50, 12, 50, 25) ])
        _RefsChecker(
          3,
          6,
          [ ("unnamed_calls.pony", 3, 6, 3, 9)
            ("unnamed_calls.pony", 23, 10, 23, 11)
            ("unnamed_calls.pony", 27, 20, 27, 23) ])
        _RefsChecker(
          4,
          6,
          [ ("unnamed_calls.pony", 4, 6, 4, 11)
            ("unnamed_calls.pony", 21, 9, 21, 10)
            ("unnamed_calls.pony", 51, 9, 51, 10) ])
        _RefsChecker(
          5,
          6,
          [ ("unnamed_calls.pony", 5, 6, 5, 14)
            ("unnamed_calls.pony", 14, 4, 14, 7) ])
        _RefsChecker(
          6,
          6,
          [ ("unnamed_calls.pony", 6, 6, 6, 10)
            ("unnamed_calls.pony", 14, 16, 14, 29)
            ("unnamed_calls.pony", 43, 52, 43, 56)
            ("unnamed_calls.pony", 44, 44, 44, 48) ])
        _RefsChecker(
          7,
          6,
          [ ("unnamed_calls.pony", 7, 6, 7, 13)
            ("unnamed_calls.pony", 17, 9, 17, 17)
            ("unnamed_calls.pony", 18, 15, 18, 22)
            ("unnamed_calls.pony", 43, 9, 43, 20)
            ("unnamed_calls.pony", 44, 9, 44, 16) ])
        _RefsChecker(
          31,
          6,
          [ ("unnamed_calls.pony", 31, 6, 31, 12)
            ("unnamed_calls.pony", 37, 38, 37, 41) ])
        _RefsChecker(
          32,
          6,
          [ ("unnamed_calls.pony", 32, 6, 32, 11)
            ("unnamed_calls.pony", 39, 10, 39, 12) ])
        _DocHighlightChecker(
          3,
          6,
          [ (3, 6, 3, 9, 1)
            (23, 10, 23, 11, 2)
            (27, 20, 27, 23, 2) ])
        _DocHighlightChecker(
          37,
          10,
          [ (37, 10, 37, 15, 3)
            (37, 32, 37, 37, 2) ]) ])

class val _RenameErrorChecker
  """
  Validates that a textDocument/rename response is an error (not a
  WorkspaceEdit) with the expected error code. Pass a String new_name to
  include it in the request params, or None to omit `newName` entirely (to
  exercise the missing-param path). If `message` is a String, the error message
  has to contain it.
  """
  let _line: I64
  let _character: I64
  let _new_name: (String val | None)
  let _expected_code: I64
  let _message: (String val | None)

  new val create(
    line': I64,
    character': I64,
    new_name: (String val | None),
    expected_code: I64,
    message: (String val | None) = None)
  =>
    _line = line'
    _character = character'
    _new_name = new_name
    _expected_code = expected_code
    _message = message

  fun lsp_method(): String =>
    Methods.text_document().rename()

  fun lsp_params(): (None | JSONObject) =>
    let pos =
      JSONObject.update(
        "position",
        JSONObject.update("line", _line).update("character", _character))
    match \exhaustive\ _new_name
    | let n: String val => pos.update("newName", n)
    | None => pos
    end

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    match \exhaustive\ res.err
    | let err: ResponseError val =>
      let same_message =
        match _message
        | let part: String val =>
          h.assert_true(err.message.contains(part), err.message)
        else
          true
        end
      h.assert_eq[I64](_expected_code, err.code, "Wrong error code") and
        same_message
    | None =>
      h.log("Expected error response but got result: " + res.string())
      false
    end

class val _RenameChecker
  """
  Validates a textDocument/rename response (WorkspaceEdit) against expected
  edits. Each expected edit is (filename_basename, start_line, start_char,
  end_line, end_char). All edits are checked against the `changes` map in the
  response regardless of which URI they appear in.
  """
  let _line: I64
  let _character: I64
  let _new_name: String val
  let _expected: Array[(String, I64, I64, I64, I64)] val

  new val create(
    line': I64,
    character': I64,
    new_name: String val,
    expected: Array[(String, I64, I64, I64, I64)] val)
  =>
    _line = line'
    _character = character'
    _new_name = new_name
    _expected = expected

  fun lsp_method(): String =>
    Methods.text_document().rename()

  fun lsp_params(): (None | JSONObject) =>
    JSONObject
      .update(
        "position",
        JSONObject.update("line", _line).update("character", _character))
      .update("newName", _new_name)

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    var ok = true
    // Collect all (file_basename, sl, sc, el, ec, newText) from changes.
    let got: Array[(String, I64, I64, I64, I64, String)] =
      Array[(String, I64, I64, I64, I64, String)].create()
    try
      let changes = JSONNav(res.result)("changes").as_object()?
      for (uri, edits_val) in changes.pairs() do
        let file = Path.base(Uris.to_path(uri))
        let edits = edits_val as JSONArray
        for edit in edits.values() do
          let range = JSONNav(edit)("range")
          let sl = range("start")("line").as_i64()?
          let sc = range("start")("character").as_i64()?
          let el = range("end")("line").as_i64()?
          let ec = range("end")("character").as_i64()?
          let new_text = JSONNav(edit)("newText").as_string()?
          got.push((file, sl, sc, el, ec, new_text))
        end
      end
    else
      h.log("Expected WorkspaceEdit with changes but got: " + res.string())
      return false
    end

    let want = _expected.size()
    let got_count = got.size()
    if not h.assert_eq[USize](
      want,
      got_count,
      "Expected " + want.string() + " edits, got " + got_count.string())
    then
      ok = false
      for (file, sl, sc, el, ec, new_text) in got.values() do
        h.log(
          "  actual edit " + file +
          " (" + sl.string() + ", " + sc.string() +
          ")–(" + el.string() + ", " + ec.string() +
          ") -> '" + new_text + "'")
      end
    end

    for (exp_file, exp_sl, exp_sc, exp_el, exp_ec) in _expected.values() do
      var found = false
      for (file, sl, sc, el, ec, new_text) in got.values() do
        if (file == exp_file) and (sl == exp_sl) and (sc == exp_sc) and
          (el == exp_el) and (ec == exp_ec) and (new_text == _new_name)
        then
          found = true
          break
        end
      end
      if not h.assert_true(
        found,
        "Expected edit " + exp_file +
        " (" + exp_sl.string() + ", " + exp_sc.string() +
        ")–(" + exp_el.string() + ", " + exp_ec.string() + ") not found")
      then
        ok = false
      end
    end
    ok

class val _PrepareRenameChecker
  """
  Validates a textDocument/prepareRename response against an expected
  identifier range.
  """
  let _line: I64
  let _character: I64
  let _expected_sl: I64
  let _expected_sc: I64
  let _expected_el: I64
  let _expected_ec: I64

  new val create(
    line': I64,
    character': I64,
    sl: I64,
    sc: I64,
    el: I64,
    ec: I64)
  =>
    _line = line'
    _character = character'
    _expected_sl = sl
    _expected_sc = sc
    _expected_el = el
    _expected_ec = ec

  fun lsp_method(): String =>
    Methods.text_document().prepare_rename()

  fun lsp_params(): (None | JSONObject) =>
    JSONObject.update(
      "position",
      JSONObject.update("line", _line).update("character", _character))

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    try
      let range = JSONNav(res.result)
      let sl = range("start")("line").as_i64()?
      let sc = range("start")("character").as_i64()?
      let el = range("end")("line").as_i64()?
      let ec = range("end")("character").as_i64()?
      var ok = true
      ok = h.assert_eq[I64](_expected_sl, sl, "Wrong start line") and ok
      ok = h.assert_eq[I64](_expected_sc, sc, "Wrong start character") and ok
      ok = h.assert_eq[I64](_expected_el, el, "Wrong end line") and ok
      ok = h.assert_eq[I64](_expected_ec, ec, "Wrong end character") and ok
      ok
    else
      h.log("Expected prepareRename range but got: " + res.string())
      false
    end

class val _PrepareRenameErrorChecker
  """
  Validates that a textDocument/prepareRename response is an error with the
  expected error code.
  """
  let _line: I64
  let _character: I64
  let _expected_code: I64

  new val create(line': I64, character': I64, expected_code: I64) =>
    _line = line'
    _character = character'
    _expected_code = expected_code

  fun lsp_method(): String =>
    Methods.text_document().prepare_rename()

  fun lsp_params(): (None | JSONObject) =>
    JSONObject.update(
      "position",
      JSONObject.update("line", _line).update("character", _character))

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    match \exhaustive\ res.err
    | let err: ResponseError val =>
      h.assert_eq[I64](_expected_code, err.code, "Wrong error code")
    | None =>
      h.log("Expected error response but got result: " + res.string())
      false
    end

class \nodoc\ iso _PrepareRenameFieldTest is UnitTest
  """
  PrepareRename on `_value` at (16, 6) in renameable.pony. Should return the
  identifier range (16,6)-(16,12) without error.
  renameable.pony layout (0-indexed lines/cols):
    line 16:  var _value: U32 = 0   _value at (16,6)-(16,12)
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/prepare_rename_field"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [_PrepareRenameChecker(16, 6, 16, 6, 16, 12)])

class \nodoc\ iso _PrepareRenameLiteralTest is UnitTest
  """
  PrepareRename on the literal `0` at (16, 20) in renameable.pony. Literals
  are not renameable — expect request_failed().
  renameable.pony layout (0-indexed lines/cols):
    line 16:  var _value: U32 = 0   literal `0` at (16,20)
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/prepare_rename_literal"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [_PrepareRenameErrorChecker(16, 20, ErrorCodes.request_failed())])

class \nodoc\ iso _PrepareRenameStdlibTest is UnitTest
  """
  PrepareRename on `U32` (stdlib type) at (16, 14) in renameable.pony.
  Stdlib symbols are outside the workspace — expect request_failed().
  renameable.pony layout (0-indexed lines/cols):
    line 16:  var _value: U32 = 0   U32 at (16,14)-(16,17)
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "rename/integration/prepare_rename_stdlib"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/renameable.pony",
      [_PrepareRenameErrorChecker(16, 14, ErrorCodes.request_failed())])

class \nodoc\ iso _RenameBindingsTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/bindings"

  fun apply(h: TestHelper) =>
    let file = "bindings.pony"
    let by: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 3, 12, 3, 14)
        (file, 4, 10, 4, 12)
        (file, 9, 16, 9, 18)
        (file, 10, 26, 10, 28)
        (file, 13, 16, 13, 18)
        (file, 42, 32, 42, 34) ]
    let shared: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 32, 19, 32, 25)
        (file, 35, 11, 35, 17)
        (file, 35, 32, 35, 38)
        (file, 38, 11, 38, 17)
        (file, 38, 32, 38, 38) ]
    _RunLspChecks(
      h,
      _server,
      "rename/bindings.pony",
      [ _RenameChecker(3, 12, "factor", by)
        _RenameChecker(10, 27, "factor", by)
        _RenameChecker(42, 32, "factor", by)
        _PrepareRenameChecker(10, 27, 10, 26, 10, 28)
        _RefsChecker(9, 16, by)
        _DocHighlightChecker(
          3,
          12,
          [ (3, 12, 3, 14, 3)
            (4, 10, 4, 12, 2)
            (9, 16, 9, 18, 2)
            (10, 26, 10, 28, 2)
            (13, 16, 13, 18, 2)
            (42, 32, 42, 34, 2) ])
        _RenameChecker(
          12,
          18,
          "offset",
          [ (file, 3, 21, 3, 25)
            (file, 4, 16, 4, 20)
            (file, 9, 24, 9, 28)
            (file, 10, 16, 10, 20)
            (file, 12, 18, 12, 22) ])
        _RenameChecker(
          1,
          6,
          "_value",
          [ (file, 1, 6, 1, 8)
            (file, 4, 5, 4, 7)
            (file, 17, 8, 17, 10)
            (file, 17, 15, 17, 17)
            (file, 20, 13, 20, 15) ])
        _RefsChecker(
          17,
          15,
          [ (file, 4, 5, 4, 7)
            (file, 17, 8, 17, 10)
            (file, 17, 15, 17, 17)
            (file, 20, 13, 20, 15) ]
          where include_declaration = false)
        _DocHighlightChecker(
          1,
          6,
          [ (1, 6, 1, 8, 3)
            (4, 5, 4, 7, 2)
            (17, 8, 17, 10, 2)
            (17, 15, 17, 17, 2)
            (20, 13, 20, 15, 2) ])
        _RenameChecker(
          24,
          31,
          "input",
          [ (file, 22, 13, 22, 16)
            (file, 23, 16, 23, 19)
            (file, 24, 18, 24, 21)
            (file, 24, 31, 24, 34)
            (file, 29, 40, 29, 43) ])
        _RenameChecker(35, 11, "size", shared)
        _RenameChecker(32, 19, "size", shared)
        _RefsChecker(32, 19, shared)
        _RefsChecker(
          38,
          11,
          [ (file, 32, 19, 32, 25)
            (file, 38, 11, 38, 17)
            (file, 38, 32, 38, 38) ])
        _DocHighlightChecker(
          32,
          19,
          [ (32, 19, 32, 25, 2)
            (35, 11, 35, 17, 3)
            (35, 32, 35, 38, 2)
            (38, 11, 38, 17, 3)
            (38, 32, 38, 38, 2) ]) ])

class \nodoc\ iso _RenameCapturesTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/captures"

  fun apply(h: TestHelper) =>
    let file = "captures.pony"
    let shared: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 20, 11, 20, 17)
        (file, 20, 32, 20, 38)
        (file, 22, 11, 22, 17)
        (file, 22, 32, 22, 38)
        (file, 26, 12, 26, 18) ]
    _RunLspChecks(
      h,
      _server,
      "rename/captures.pony",
      [ _RefsChecker(
          4,
          34,
          [ (file, 4, 18, 4, 24)
            (file, 4, 34, 4, 40) ]
          where include_declaration = false)
        _RenameChecker(
          12,
          15,
          "key",
          [ (file, 10, 17, 10, 22)
            (file, 12, 15, 12, 20) ])
        _RenameChecker(
          16,
          28,
          "input",
          [ (file, 15, 14, 15, 15)
            (file, 16, 24, 16, 25)
            (file, 16, 28, 16, 29) ])
        _RenameChecker(22, 11, "size", shared)
        _RenameChecker(26, 12, "size", shared)
        _RenameChecker(
          30,
          14,
          "value",
          [ (file, 29, 14, 29, 17)
            (file, 29, 32, 29, 35)
            (file, 30, 14, 30, 17)
            (file, 30, 47, 30, 50) ])
        _RenameChecker(
          34,
          49,
          "last",
          [ (file, 33, 29, 33, 30)
            (file, 33, 45, 33, 46)
            (file, 34, 49, 34, 50) ])
        _PrepareRenameChecker(34, 49, 34, 49, 34, 50)
        _DocHighlightChecker(
          34,
          49,
          [ (33, 29, 33, 30, 3)
            (33, 45, 33, 46, 2)
            (34, 49, 34, 50, 2) ])
        _RenameChecker(
          42,
          8,
          "item",
          [ (file, 42, 8, 42, 13)
            (file, 44, 16, 44, 21)
            (file, 44, 39, 44, 44) ])
        _RenameChecker(
          43,
          8,
          "item",
          [ (file, 43, 8, 43, 14)
            (file, 44, 23, 44, 29)
            (file, 44, 47, 44, 53) ])
        _RenameChecker(
          49,
          10,
          "item",
          [ (file, 49, 10, 49, 15)
            (file, 50, 18, 50, 23)
            (file, 50, 33, 50, 38) ])
        _RenameErrorChecker(
          37,
          9,
          "text",
          ErrorCodes.request_failed(),
          "a parameter that has to have the same name is outside the workspace")
      ])

class \nodoc\ iso _RenameReceiverTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/receiver"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/receiver.pony",
      [ _RenameChecker(
          2,
          20,
          "second",
          [ ("receiver.pony", 2, 20, 2, 21)
            ("receiver.pony", 2, 40, 2, 41)
            ("partial.pony", 3, 12, 3, 13) ])
        _RenameChecker(
          8,
          10,
          "item",
          [ ("receiver.pony", 8, 10, 8, 11)
            ("receiver.pony", 8, 26, 8, 27) ])
        _RenameChecker(
          5,
          39,
          "item",
          [ ("receiver.pony", 4, 14, 4, 20)
            ("receiver.pony", 5, 38, 5, 44) ])
        _RefsChecker(
          13,
          34,
          [("receiver.pony", 13, 33, 13, 38)]
          where include_declaration = false)
        _DocHighlightChecker(
          13,
          34,
          [ (10, 29, 10, 34, 3)
            (13, 33, 13, 38, 2) ])
        _RenameErrorChecker(
          13,
          34,
          "item",
          ErrorCodes.request_failed(),
          "assignment requires a parameter named 'value'") ])

class \nodoc\ iso _RenamePartialTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/partial"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "rename/partial.pony",
      [ _RenameChecker(
          3,
          12,
          "second",
          [ ("receiver.pony", 2, 20, 2, 21)
            ("receiver.pony", 2, 40, 2, 41)
            ("partial.pony", 3, 12, 3, 13) ])
        _DocHighlightChecker(3, 12, [(3, 12, 3, 13, 2)]) ])

class \nodoc\ iso _RenameSelectedTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/selected"

  fun apply(h: TestHelper) =>
    let file = "selected.pony"
    _RunLspChecks(
      h,
      _server,
      "rename/selected.pony",
      [ _RenameChecker(
          1,
          15,
          "second",
          [ (file, 1, 15, 1, 16)
            (file, 8, 16, 8, 17)
            (file, 10, 14, 10, 15) ])
        _RenameChecker(20, 25, "item", [(file, 20, 25, 20, 26)])
        _RenameChecker(
          37,
          24,
          "item",
          [ (file, 16, 24, 16, 25)
            (file, 24, 24, 24, 25)
            (file, 28, 24, 28, 25)
            (file, 37, 24, 37, 25) ])
        _RenameErrorChecker(
          40,
          31,
          "item",
          ErrorCodes.request_failed(),
          "assignment requires a parameter named 'value'")
        _PrepareRenameErrorChecker(40, 31, ErrorCodes.request_failed())
        _PrepareRenameChecker(46, 49, 46, 49, 46, 54)
        _RenameChecker(
          46,
          49,
          "item",
          [ (file, 45, 29, 45, 34)
            (file, 46, 49, 46, 54) ]) ])

class \nodoc\ iso _RenameInferredTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/inferred"

  fun apply(h: TestHelper) =>
    let file = "inferred.pony"
    _RunLspChecks(
      h,
      _server,
      "rename/inferred.pony",
      [ _RenameChecker(
          9,
          30,
          "input",
          [ (file, 9, 30, 9, 31)
            (file, 16, 24, 16, 25)
            (file, 17, 32, 17, 33) ])
        _RenameChecker(
          18,
          12,
          "other",
          [ (file, 9, 37, 9, 38)
            (file, 16, 31, 16, 32)
            (file, 18, 12, 18, 13) ])
        _RefsChecker(12, 31, [(file, 12, 31, 12, 32)]) ])

class \nodoc\ iso _RenameQualifiedTest is UnitTest
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "rename/integration/qualified"

  fun apply(h: TestHelper) =>
    let file = "qualified.pony"
    let data: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 1, 25, 1, 29)
        (file, 3, 31, 3, 35) ]
    let count: Array[(String, I64, I64, I64, I64)] val =
      [ (file, 4, 22, 4, 27)
        (file, 7, 22, 7, 27) ]
    _RunLspChecks(
      h,
      _server,
      "rename/qualified.pony",
      [ _RenameChecker(1, 25, "item", data)
        _RenameChecker(3, 31, "item", data)
        _SigHelpChecker(3, 38, "process", 0, None, "data: A")
        _RenameChecker(4, 22, "size", count)
        _RenameChecker(7, 22, "size", count) ])
