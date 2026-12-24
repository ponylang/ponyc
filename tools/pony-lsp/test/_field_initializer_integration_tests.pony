use ".."
use "pony_test"
use "files"

primitive \nodoc\ _FieldInitializerIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_FieldInitializerSelectionTest.create(server))
    test(_FieldInitializerOutlineTest.create(server))
    test(_FieldInitializerFoldingTest.create(server))

primitive \nodoc\ _FieldInitializerFixture
  fun file(): String => "field_initializers/field_initializers.pony"

class \nodoc\ iso _FieldInitializerSelectionTest is UnitTest
  """
  The selection grows from an initializer to its field and not to a constructor.
  A constructor doesn't include the fields.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "field_initializer/integration/selection"

  fun apply(h: TestHelper) =>
    let file: _SrRange = (0, 0, 95, 7)
    let two: _SrRange = (5, 0, 19, 13)
    let two_members: _SrRange = (6, 2, 19, 13)
    _RunLspChecks(
      h,
      _server,
      _FieldInitializerFixture.file(),
      [ // `1` in `first`
        _SelectionRangeChainChecker(
          (8, 6),
          [ (8, 6, 8, 7)
            (7, 4, 11, 7)
            (6, 2, 11, 7)
            two_members
            two
            file ]
          where exactly = true)
        // `first` in `second`
        _SelectionRangeChainChecker(
          (12, 19),
          [(12, 19, 12, 24); (12, 2, 12, 24); two_members; two; file]
          where exactly = true)
        // `arg` in the first constructor
        _SelectionRangeChainChecker(
          (15, 13),
          [(15, 13, 15, 20); (15, 2, 16, 15); two_members; two; file]
          where exactly = true)
        // `1` in `only`, in a class without a written constructor
        _SelectionRangeChainChecker(
          (24, 6),
          [ (24, 6, 24, 7)
            (23, 4, 27, 7)
            (22, 2, 27, 7)
            (21, 0, 27, 7)
            file ]
          where exactly = true)
        // `a` in the second version of the constructor
        _SelectionRangeChainChecker(
          (35, 13),
          [ (35, 13, 35, 17)
            (35, 2, 36, 8)
            (30, 2, 36, 8)
            (29, 0, 36, 8)
            file ]
          where exactly = true)
        // `1` in the field of an object literal that is an actor
        _SelectionRangeChainChecker(
          (43, 10),
          [ (43, 10, 43, 11)
            (42, 8, 46, 11)
            (41, 6, 46, 11)
            (40, 4, 48, 7)
            (39, 2, 48, 7)
            (38, 0, 48, 7)
            file ]
          where exactly = true)
        // `1` in `list`, which has a docstring after the initializer
        _SelectionRangeChainChecker(
          (52, 4),
          [ (52, 4, 52, 5)
            (51, 24, 52, 5)
            (51, 24, 54, 3)
            (51, 2, 57, 5)
            (51, 2, 60, 21)
            (50, 0, 60, 21)
            file ]
          where exactly = true)
        // `1` in `nested`, in a literal in the initializer of `actor_literal`
        _SelectionRangeChainChecker(
          (75, 10),
          [ (75, 10, 75, 11)
            (74, 8, 78, 11)
            (73, 6, 78, 11)
            (72, 4, 80, 7)
            (71, 2, 80, 7)
            (63, 2, 83, 21)
            (62, 0, 83, 21)
            file ]
          where exactly = true)
        // `n` in `captured`, in an actor literal that captures a variable
        _SelectionRangeChainChecker(
          (90, 10),
          [ (90, 10, 90, 11)
            (89, 8, 93, 11)
            (88, 6, 93, 11)
            (87, 4, 95, 7)
            (86, 2, 95, 7)
            (85, 0, 95, 7)
            file ]
          where exactly = true) ])

class \nodoc\ iso _FieldInitializerOutlineTest is UnitTest
  """
  The range of a field includes its initializer.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "field_initializer/integration/outline"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      _FieldInitializerFixture.file(),
      [ _DocSymRangeChecker(
          "first", "_TwoConstructors", (6, 2, 11, 7), (6, 6, 6, 11))
        _DocSymRangeChecker(
          "second", "_TwoConstructors", (12, 2, 12, 24), (12, 6, 12, 12))
        _DocSymRangeChecker(
          "third", "_TwoConstructors", (13, 2, 13, 15), (13, 6, 13, 11))
        _DocSymRangeChecker(
          "other", "_TwoConstructors", (18, 2, 19, 13), (18, 6, 18, 11))
        _DocSymRangeChecker(
          "only", "_NoConstructor", (22, 2, 27, 7), (22, 6, 22, 10))
        _DocSymRangeChecker(
          "list", "_SpecializedConstructor", (30, 2, 30, 35), (30, 8, 30, 12))
      ])

class \nodoc\ iso _FieldInitializerFoldingTest is UnitTest
  """
  A block or a literal in an initializer has one fold, no matter how many
  constructors the type has.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "field_initializer/integration/folding"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      _FieldInitializerFixture.file(),
      [ _FoldingRangeChecker(
          [ (5, 19)
            (7, 10) // in `first`
            (15, 16)
            (18, 19)
            (21, 26)
            (23, 26) // in `only`
            (29, 36)
            (32, 33)
            (35, 36)
            (38, 47)
            (39, 47)
            (40, 47)
            (42, 45) // in the field of the actor literal
            (50, 60)
            (62, 83)
            (64, 68) // `lambda`
            (65, 68)
            (72, 79) // `actor_literal`
            (74, 77) // in `nested`
            (85, 94)
            (86, 94)
            (87, 94)
            (89, 92) // in `captured`
          ])])
