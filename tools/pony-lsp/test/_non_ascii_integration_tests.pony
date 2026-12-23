use ".."
use "files"
use "pony_test"

// The compiler counts columns in bytes, and the client in UTF-16 code units. In
// `non_ascii.pony`, there are characters with two, three and four bytes before
// the names. The one with four bytes has two code units.
primitive \nodoc\ _NonAsciiIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_NonAsciiRenameTest.create(server))
    test(_NonAsciiReferencesTest.create(server))
    test(_NonAsciiHoverTest.create(server))
    test(_NonAsciiOutlineTest.create(server))
    test(_NonAsciiHintsTest.create(server))
    test(_NonAsciiCallHierarchyTest.create(server))
    test(_NonAsciiTypeHierarchyTest.create(server))

class \nodoc\ iso _NonAsciiRenameTest is UnitTest
  """
  Rename changes only the name in each place.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "non_ascii/integration/rename"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "non_ascii/non_ascii.pony",
      [ _RenameChecker(
          13,
          32,
          "welcome",
          [ ("non_ascii.pony", 4, 17, 4, 22)
            ("non_ascii.pony", 13, 32, 13, 37)
            ("non_ascii.pony", 14, 45, 14, 50)
            ("non_ascii.pony", 17, 23, 17, 28) ])
        _RenameChecker(
          4,
          17,
          "welcome",
          [ ("non_ascii.pony", 4, 17, 4, 22)
            ("non_ascii.pony", 13, 32, 13, 37)
            ("non_ascii.pony", 14, 45, 14, 50)
            ("non_ascii.pony", 17, 23, 17, 28) ])
        _RenameChecker(
          14,
          37,
          "person",
          [ ("non_ascii.pony", 12, 8, 12, 15)
            ("non_ascii.pony", 13, 24, 13, 31)
            ("non_ascii.pony", 14, 37, 14, 44) ])
        _RenameChecker(
          14,
          20,
          "number",
          [ ("non_ascii.pony", 13, 48, 13, 53)
            ("non_ascii.pony", 14, 20, 14, 25) ])
        _RenameChecker(
          8,
          33,
          "y",
          [ ("non_ascii.pony", 8, 17, 8, 18)
            ("non_ascii.pony", 8, 33, 8, 34) ])
        _PrepareRenameChecker(14, 20, 14, 20, 14, 25) ])

class \nodoc\ iso _NonAsciiReferencesTest is UnitTest
  """
  References, highlights and the definition have the range of their text.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "non_ascii/integration/references"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "non_ascii/non_ascii.pony",
      [ _RefsChecker(
          14,
          45,
          [ ("non_ascii.pony", 4, 17, 4, 22)
            ("non_ascii.pony", 13, 32, 13, 37)
            ("non_ascii.pony", 14, 45, 14, 50)
            ("non_ascii.pony", 17, 23, 17, 28) ])
        _DocHighlightChecker(
          13,
          48,
          [ (13, 48, 13, 53, 3)
            (14, 20, 14, 25, 2) ])
        _DefinitionChecker(
          13,
          32,
          [ ("non_ascii.pony", (4, 13), (5, 21)) ]) ])

class \nodoc\ iso _NonAsciiHoverTest is UnitTest
  """
  Hover has the range of the name, and finds a name after `let`. On the keyword
  of a declaration, it has no result.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "non_ascii/integration/hover"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "non_ascii/non_ascii.pony",
      [ _HoverChecker(
          13, 32, ["fun box greet"]
          where range = (13, 32, 13, 37))
        _HoverChecker(13, 48, ["let count: U32"])
        _HoverChecker(4, 13, []) ])

class \nodoc\ iso _NonAsciiOutlineTest is UnitTest
  """
  A declaration can start after a comment on the same line.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "non_ascii/integration/outline"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "non_ascii/non_ascii.pony",
      [ _DocSymRangeChecker(
          "NonAscii", None, (3, 11, 8, 38), (3, 17, 3, 25))
        _DocSymRangeChecker(
          "greet", "NonAscii", (4, 13, 5, 21), (4, 17, 4, 22))
        _SelectionRangeChecker(
          recover val
            [as _SrCheck: (14, 20, 3, (14, 20, 14, 25))]
          end) ])

class \nodoc\ iso _NonAsciiHintsTest is UnitTest
  """
  An inlay hint is after the name, and only in the range that the client asks
  for. Signature help finds the second argument.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "non_ascii/integration/hints"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "non_ascii/non_ascii.pony",
      [ _InlayHintChecker(
          [ (13, 53, ": U32") ],
          (13, 53, 13, 54))
        _SigHelpChecker(
          14, 56, "greet", 1) ])

class \nodoc\ iso _NonAsciiCallHierarchyTest is UnitTest
  """
  The items and the calls have the range of their text. The range of a method
  ends before a closing bracket.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "non_ascii/integration/call_hierarchy"

  fun apply(h: TestHelper) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let path = "non_ascii/non_ascii.pony"
    let item_uri = Uris.from_path(Path.join(workspace_dir, path))
    _RunLspChecks(
      h,
      _server,
      path,
      [ _PrepareCHierChecker(
          (13, 32),
          _CHierItem(
              "greet",
              6,
              "NonAscii",
              workspace_dir,
              path,
              (4, 17, 4, 22),
              (4, 13, 5, 21)))
        _CHierCallsChecker(
          Methods.call_hierarchy().incoming_calls(),
          "from",
          item_uri,
          (4, 17),
          [ _CHierExpected(
              _CHierItem(
              "use_greeter",
              6,
              "NonAsciiUser",
              workspace_dir,
              path,
              (11, 6, 11, 17),
              (11, 2, 14, 59)),
              [ (13, 32, 13, 37)
                (14, 45, 14, 50) ])
            _CHierExpected(
              _CHierItem(
              "greet_once",
              6,
              "NonAsciiUser",
              workspace_dir,
              path,
              (16, 6, 16, 16),
              (16, 2, 17, 32)),
              [(17, 23, 17, 28)]) ])
        _CHierCallsChecker(
          Methods.call_hierarchy().outgoing_calls(),
          "to",
          item_uri,
          (16, 6),
          [ _CHierExpected(
              _CHierItem(
              "greet",
              6,
              "NonAscii",
              workspace_dir,
              path,
              (4, 17, 4, 22),
              (4, 13, 5, 21)),
              [(17, 23, 17, 28)]) ]) ])

class \nodoc\ iso _NonAsciiTypeHierarchyTest is UnitTest
  """
  The items have the range of their text.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "non_ascii/integration/type_hierarchy"

  fun apply(h: TestHelper) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let path = "non_ascii/non_ascii.pony"
    _RunLspChecks(
      h,
      _server,
      path,
      [ _PrepareTypeHierarchyChecker(
          (3, 17),
          _THierExpected(
              "NonAscii",
              5,
              workspace_dir,
              path,
              (3, 17, 3, 25),
              (3, 11, 8, 38)))
        _THierItemsChecker(
          Methods.type_hierarchy().supertypes(),
          workspace_dir,
          path,
          (3, 17),
          [ _THierExpected(
              "NonAsciiTrait",
              11,
              workspace_dir,
              path,
              (0, 17, 0, 30),
              (0, 11, 1, 24)) ])
        _THierItemsChecker(
          Methods.type_hierarchy().subtypes(),
          workspace_dir,
          path,
          (0, 17),
          [ _THierExpected(
              "NonAscii",
              5,
              workspace_dir,
              path,
              (3, 17, 3, 25),
              (3, 11, 8, 38)) ]) ])
