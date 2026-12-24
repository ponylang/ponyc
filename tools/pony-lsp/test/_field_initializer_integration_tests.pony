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
    test(_FieldInitializerObjectLiteralTest.create(server))
    test(_FieldInitializerAddedNodesTest.create(server))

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

class \nodoc\ iso _FieldInitializerObjectLiteralTest is UnitTest
  """
  The compiler leaves the initializers of an object literal that isn't an
  actor, and the captures of a lambda, in the method. The selection still grows
  to the field or capture and then to the whole literal. A block in an
  initializer has one fold. The definition of a field or a capture includes its
  initializer.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "field_initializer/integration/object_literal"

  fun apply(h: TestHelper) =>
    let file: _SrRange = (0, 0, 44, 18)
    let literal: _SrRange = (2, 4, 11, 7)
    let method: _SrRange = (1, 2, 11, 7)
    let only_fields: _SrRange = (24, 4, 28, 7)
    let only_fields_method: _SrRange = (23, 2, 28, 7)
    let captures_body: _SrRange = (31, 4, 35, 54)
    let captures: _SrRange = (30, 2, 35, 54)
    _RunLspChecks(
      h,
      _server,
      "field_initializers/object_literals.pony",
      [ // `1` in `first`
        _SelectionRangeChainChecker(
          (5, 10),
          [ (5, 10, 5, 11)
            (4, 8, 8, 11)
            (3, 6, 8, 11)
            literal
            method
            file ]
          where exactly = true)
        // the name `second`
        _SelectionRangeChainChecker(
          (9, 10), [(9, 6, 9, 32); literal; method; file] where exactly = true)
        // `second` in `get`
        _SelectionRangeChainChecker(
          (10, 23),
          [(10, 23, 10, 29); (10, 6, 10, 29); literal; method; file]
          where exactly = true)
        // `5` in `inner`, in a literal in the initializer of `outer`
        _SelectionRangeChainChecker(
          (17, 26),
          [ (17, 26, 17, 27)
            (17, 10, 17, 27)
            (16, 8, 19, 11)
            (15, 6, 19, 11)
            (14, 4, 21, 7)
            (13, 2, 21, 7)
            file ]
          where exactly = true)
        // `1` in `third`, in a literal without methods
        _SelectionRangeChainChecker(
          (26, 21),
          [ (26, 21, 26, 22)
            (26, 8, 26, 33)
            (25, 6, 26, 33)
            only_fields
            only_fields_method
            file ]
          where exactly = true)
        // `let` of `third`
        _SelectionRangeChainChecker(
          (25, 6),
          [(25, 6, 26, 33); only_fields; only_fields_method; file]
          where exactly = true)
        // `n` in the capture `a`. The inferred type of the variable is the type
        // of the lambda.
        _SelectionRangeChainChecker(
          (31, 25),
          [ (31, 25, 31, 26)
            (31, 25, 31, 28)
            (31, 25, 31, 30)
            (31, 21, 31, 30)
            (31, 17, 31, 42)
            (31, 4, 31, 42)
            captures_body
            captures
            file ]
          where exactly = true)
        // `n` in the capture `b`, which has a type
        _SelectionRangeChainChecker(
          (33, 22),
          [ (33, 22, 33, 23)
            (33, 14, 33, 23)
            (33, 10, 33, 35)
            (33, 4, 33, 36)
            captures_body
            captures
            file ]
          where exactly = true)
        // the captured variable `n`. Its type is written before the lambda.
        _SelectionRangeChainChecker(
          (34, 14),
          [ (34, 14, 34, 15)
            (34, 10, 34, 27)
            (34, 4, 34, 28)
            captures_body
            captures
            file ]
          where exactly = true)
        // `x`, in a literal that is the value of a discarded capture
        _SelectionRangeChainChecker(
          (35, 29),
          [ (35, 25, 35, 38)
            (35, 18, 35, 42)
            (35, 10, 35, 53)
            (35, 4, 35, 54)
            captures_body
            captures
            file ]
          where exactly = true)
        // after `x`, which is close after `object`
        _SelectionRangeChainChecker(
          (35, 30),
          [ (35, 25, 35, 38)
            (35, 18, 35, 42)
            (35, 10, 35, 53)
            (35, 4, 35, 54)
            captures_body
            captures
            file ]
          where exactly = true)
        // `let` of `fifth`. The compiler puts a constructor there too.
        _SelectionRangeChainChecker(
          (41, 6),
          [ (41, 6, 41, 23)
            (40, 18, 43, 7)
            (40, 4, 43, 7)
            (40, 4, 44, 18)
            (39, 2, 44, 18)
            file ]
          where exactly = true)
        // `n` in the body of a lambda that captures it
        _DefinitionChecker(
          34, 24, [("object_literals.pony", (34, 14), (34, 15))])
        // `second` in `get`
        _DefinitionChecker(
          10, 23, [("object_literals.pony", (9, 6), (9, 32))])
        _FoldingRangeChecker(
          [ (0, 44)
            (1, 10)
            (2, 10)
            (4, 7) // in `first`
            (13, 20)
            (14, 20)
            (16, 18)
            (23, 27)
            (24, 27)
            (30, 35)
            (39, 44)
            (40, 42)
          ])])

class \nodoc\ iso _FieldInitializerAddedNodesTest is UnitTest
  """
  The compiler adds nodes to the type that it makes for a literal, at positions
  that have something else in the source. The selection starts from what is
  written there.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "field_initializer/integration/added_nodes"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "field_initializers/added_nodes.pony",
      [ // `object` of a literal in a variable
        _SelectionRangeChainChecker(
          (2, 12),
          [ (2, 12, 2, 18)
            (2, 12, 6, 7)
            (2, 4, 6, 7)
            (2, 4, 7, 5)
            (1, 2, 7, 5)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // `let` of `k`, where the constructor that the compiler adds is
        _SelectionRangeChainChecker(
          (3, 6),
          [ (3, 6, 3, 23)
            (2, 12, 6, 7)
            (2, 4, 6, 7)
            (2, 4, 7, 5)
            (1, 2, 7, 5)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // after `k`, where a parameter of that constructor has a longer name
        _SelectionRangeChainChecker(
          (3, 11),
          [ (3, 6, 3, 23)
            (2, 12, 6, 7)
            (2, 4, 6, 7)
            (2, 4, 7, 5)
            (1, 2, 7, 5)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // after `j`
        _SelectionRangeChainChecker(
          (4, 11),
          [ (4, 6, 4, 31)
            (2, 12, 6, 7)
            (2, 4, 6, 7)
            (2, 4, 7, 5)
            (1, 2, 7, 5)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // `U8` in the type of `j`, which that parameter has too
        _SelectionRangeChainChecker(
          (4, 19),
          [ (4, 19, 4, 21)
            (4, 18, 4, 22)
            (4, 13, 4, 22)
            (4, 6, 4, 31)
            (2, 12, 6, 7)
            (2, 4, 6, 7)
            (2, 4, 7, 5)
            (1, 2, 7, 5)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // `let` of `k`, in a literal without methods
        _SelectionRangeChainChecker(
          (11, 6),
          [ (11, 6, 11, 23)
            (10, 12, 12, 7)
            (10, 4, 12, 7)
            (9, 2, 12, 7)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // the first use of `n`, where the compiler captures it
        _SelectionRangeChainChecker(
          (17, 8),
          [ (17, 8, 17, 9)
            (17, 8, 17, 11)
            (17, 8, 17, 13)
            (16, 6, 17, 13)
            (15, 12, 18, 7)
            (15, 4, 18, 7)
            (14, 2, 18, 7)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // the first use of `n`, in an actor literal
        _SelectionRangeChainChecker(
          (22, 18),
          [ (22, 18, 22, 19)
            (22, 18, 22, 21)
            (22, 18, 22, 23)
            (22, 6, 22, 23)
            (21, 12, 24, 7)
            (21, 4, 24, 7)
            (20, 2, 24, 7)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // `{`, where the constructor of a lambda is
        _SelectionRangeChainChecker(
          (27, 12),
          [ (27, 12, 27, 13)
            (27, 12, 29, 5)
            (27, 4, 29, 5)
            (26, 2, 29, 5)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // `n` in the discarded capture, which has no step of its own
        _SelectionRangeChainChecker(
          (27, 31),
          [ (27, 31, 27, 32)
            (27, 31, 27, 34)
            (27, 31, 27, 36)
            (27, 12, 29, 5)
            (27, 4, 29, 5)
            (26, 2, 29, 5)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // the name `b`
        _SelectionRangeChainChecker(
          (27, 38),
          [ (27, 38, 27, 60)
            (27, 12, 29, 5)
            (27, 4, 29, 5)
            (26, 2, 29, 5)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // after `k`, in a literal that the compiler copies for each constructor
        _SelectionRangeChainChecker(
          (37, 11),
          [ (37, 6, 37, 23)
            (36, 4, 38, 7)
            (35, 2, 38, 7)
            (35, 2, 41, 21)
            (34, 0, 41, 21)
            (0, 0, 55, 7) ]
          where exactly = true)
        // `object` of a literal without methods, where its members are
        _SelectionRangeChainChecker(
          (10, 12),
          [ (10, 12, 10, 18)
            (10, 12, 12, 7)
            (10, 4, 12, 7)
            (9, 2, 12, 7)
            (0, 0, 32, 52)
            (0, 0, 55, 7) ]
          where exactly = true)
        // `let` of `sum`, where the constructor of the class assigns it
        _SelectionRangeChainChecker(
          (44, 2),
          [ (44, 2, 44, 21)
            (43, 0, 55, 7)
            (0, 0, 55, 7) ]
          where exactly = true)
        // the `:` of a type parameter, which the type of the literal has too
        _SelectionRangeChainChecker(
          (46, 15),
          [ (46, 2, 49, 7)
            (43, 0, 55, 7)
            (0, 0, 55, 7) ]
          where exactly = true)
        // after `n`, where the longer name of the captured field is
        _SelectionRangeChainChecker(
          (53, 25),
          [ (53, 20, 53, 26)
            (53, 6, 53, 26)
            (52, 12, 55, 7)
            (52, 4, 55, 7)
            (51, 2, 55, 7)
            (43, 0, 55, 7)
            (0, 0, 55, 7) ]
          where exactly = true)
        // a lambda type in the type of an array. The compiler makes a type for
        // it, and the array has the only reference to that.
        _SelectionRangeChainChecker(
          (32, 18), [(32, 16, 32, 26); (32, 12, 32, 52); (32, 4, 32, 52)])
        // `a` and `b` in the body of the lambda
        _DefinitionChecker(28, 6, [("added_nodes.pony", (27, 16), (27, 25))])
        _DefinitionChecker(28, 10, [("added_nodes.pony", (27, 38), (27, 60))])
      ])
