use ".."
use "pony_test"
use "files"
use "json"

primitive \nodoc\ _SelectionRangeIntegrationTests is TestList
  new make() => None

  fun tag tests(test: PonyTest) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    let server = _LspTestServer(workspace_dir)
    test(_SelectionRangeTokenTest.create(server))
    test(_SelectionRangeMethodTest.create(server))
    test(_SelectionRangeWhitespaceTest.create(server))
    test(_SelectionRangeKeywordTest.create(server))
    test(_SelectionRangePositionsArrayTest.create(server))
    test(_SelectionRangeEmptyPositionsTest.create(server))
    test(_SelectionRangePrimitiveBoundTest.create(server))
    test(_SelectionRangeCrossFileTraitTest.create(server))
    test(_SelectionRangeWrittenTypesTest.create(server))
    test(_SelectionRangeTypeArgumentsTest.create(server))
    test(_SelectionRangeSpecializedMethodTest.create(server))
    test(_SelectionRangeLiteralsTest.create(server))
    test(_SelectionRangeCallsTest.create(server))

class \nodoc\ iso _SelectionRangeTokenTest is UnitTest
  """
  Cursor on `x` (body expression) at line 27, character 4 (0-indexed) in
  `fun value(x: U32): U32 => x`. Expects a chain of at least 3 SelectionRange
  entries with monotonically expanding ranges, innermost exactly (27,4)-(27,5).

  selection_range.pony layout (0-indexed):
    line 0-20:  module docstring
    line 21:    (blank)
    line 22:    class SelectionRange
    line 23-25: class docstring
    line 26:      fun value(x: U32): U32 =>
    line 27:        x
    line 28:    (blank)
    line 29:      fun compute(a: U32, b: U32): U32 =>
    line 30:        a + b
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/token"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/selection_range.pony",
      [ _SelectionRangeChecker(recover val
          [as _SrCheck: (27, 4, 3, (27, 4, 27, 5))]
        end)])

class \nodoc\ iso _SelectionRangeMethodTest is UnitTest
  """
  Cursor on `a` at line 30, character 4 (0-indexed) in `fun compute(...)`.
  Expects a chain of at least 3 SelectionRange entries, innermost exactly
  (30,4)-(30,5).

  selection_range.pony layout (0-indexed):
    line 30:     a + b
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/method"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/selection_range.pony",
      [ _SelectionRangeChecker(recover val
          [as _SrCheck: (30, 4, 3, (30, 4, 30, 5))]
        end)])

class \nodoc\ iso _SelectionRangeWhitespaceTest is UnitTest
  """
  Cursor on blank line 28, character 0 (0-indexed). No AST node at that
  position — expects a JSON null entry in the response array.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/whitespace"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/selection_range.pony",
      [ _SelectionRangeChecker(recover val
          [as _SrCheck: (28, 0, 0, None)]
        end)])

class \nodoc\ iso _SelectionRangeKeywordTest is UnitTest
  """
  Cursor on the `fun` keyword at line 26, character 2 (0-indexed) in
  `  fun value(x: U32): U32 =>`. The cursor is on a keyword token rather
  than an identifier or expression — exercises the keyword-node code path.
  Expects a chain of at least 3 SelectionRange entries (fun → class → module).
  The innermost range is not pinned: declaration keyword nodes use end_pos()
  for their extent and the exact LSP span depends on ponyc AST internals.

  selection_range.pony layout (0-indexed):
    line 26:      fun value(x: U32): U32 =>
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/keyword"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/selection_range.pony",
      [ _SelectionRangeChecker(recover val
          [as _SrCheck: (26, 2, 3, None)]
        end)])

class \nodoc\ iso _SelectionRangePositionsArrayTest is UnitTest
  """
  Sends two positions in a single textDocument/selectionRange request.

  Position 0: cursor on `x` at line 27, character 4 → expects a non-null
  SelectionRange chain (the production code path).
  Position 1: cursor on blank line 28, character 0 → expects JSON null.

  This exercises:
  - The `"positions"` array parsing branch in
    workspace_manager.be selection_range
  - The parallel response array (one entry per input position, in order)
  - That a no-node position produces null without dropping the entry
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/positions_array"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/selection_range.pony",
      [ _SelectionRangeChecker(recover val
          [as _SrCheck: (27, 4, 3, (27, 4, 27, 5)); (28, 0, 0, None)]
        end)])

class \nodoc\ iso _SelectionRangeEmptyPositionsTest is UnitTest
  """
  Sends an empty `"positions"` array. Expects an empty response array `[]`.

  Exercises the zero-position path in workspace_manager.be selection_range:
  the positions loop runs zero iterations and the response is an empty
  JSONArray rather than null.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/empty_positions"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/selection_range.pony",
      [ _SelectionRangeChecker(recover val
          Array[_SrCheck]
        end)])

// (line, character, min_depth, expected_innermost)
// min_depth = 0: expect a null response entry (no AST node at this position)
// min_depth > 0: expect a chain of >= min_depth entries with optional
// exact innermost (startLine, startChar, endLine, endChar)
type _SrCheck is (I64, I64, USize, (None | (I64, I64, I64, I64)))

class val _SelectionRangeChecker
  """
  Validates a textDocument/selectionRange response.

  Each entry in `_checks` corresponds to one requested position. Positions are
  sent via `lsp_params()` and responses are validated in order:
  - min_depth = 0: expect a null entry (no AST node at that position).
  - min_depth > 0: expect a SelectionRange chain of at least that depth, with
    monotonically expanding ranges and an optional exact innermost check.
  """
  let _checks: Array[_SrCheck] val

  new val create(checks': Array[_SrCheck] val) =>
    _checks = checks'

  fun lsp_method(): String =>
    Methods.text_document().selection_range()

  fun lsp_params(): (None | JSONObject) =>
    var positions = JSONArray
    for c in _checks.values() do
      positions =
        positions.push(
          JSONObject.update("line", c._1).update("character", c._2))
    end
    JSONObject.update("positions", positions)

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    try
      let result_arr = res.result as JSONArray
      if not h.assert_true(
        result_arr.size() == _checks.size(),
        "expected " + _checks.size().string() + " response entries, got " +
        result_arr.size().string())
      then
        return false
      end
      var ok = true
      for (i, entry_check) in _checks.pairs() do
        let entry = result_arr(i)?
        let min_depth = entry_check._3
        if min_depth == 0 then
          // Expect null — no AST node at this position.
          if not h.assert_true(
            entry is None,
            "positions[" + i.string() + "]: expected null, got: " +
            JSONPrinter.print(entry))
          then
            ok = false
          end
        else
          // Expect a SelectionRange chain.
          let chain = _flatten_chain(entry)
          if not h.assert_true(
            chain.size() >= min_depth,
            "positions[" + i.string() + "]: expected chain depth >= " +
            min_depth.string() + ", got " + chain.size().string() +
            "\n" + _describe_chain(chain))
          then
            ok = false
          end
          // Innermost range: verify the exact token extent when expected.
          match entry_check._4
          | (let esl: I64, let esc: I64, let eel: I64, let eec: I64) =>
            try
              let inner = chain(0)?
              if not h.assert_true(
                (inner._1 == esl) and (inner._2 == esc) and
                (inner._3 == eel) and (inner._4 == eec),
                "positions[" + i.string() + "]: expected innermost " +
                _range_str(esl, esc, eel, eec) +
                ", got " + _range_str(inner._1, inner._2, inner._3, inner._4))
              then
                ok = false
              end
            end
          end
          // Monotonic containment: each inner range must fit inside its parent.
          var j: USize = 0
          while (j + 1) < chain.size() do
            try
              let inner = chain(j)?
              let outer = chain(j + 1)?
              let start_ok =
                (outer._1 < inner._1) or
                ((outer._1 == inner._1) and (outer._2 <= inner._2))
              let end_ok =
                (outer._3 > inner._3) or
                ((outer._3 == inner._3) and (outer._4 >= inner._4))
              if not h.assert_true(
                start_ok and end_ok,
                "positions[" + i.string() + "] range " + j.string() +
                " not contained in parent " + (j + 1).string() + ": " +
                _range_str(inner._1, inner._2, inner._3, inner._4) +
                " vs " + _range_str(outer._1, outer._2, outer._3, outer._4))
              then
                ok = false
              end
              // Deduplication: each entry must differ from its parent.
              if not h.assert_true(
                (inner._1 != outer._1) or (inner._2 != outer._2) or
                (inner._3 != outer._3) or (inner._4 != outer._4),
                "positions[" + i.string() + "] range " + j.string() +
                " has identical span to parent " + (j + 1).string() + ": " +
                _range_str(inner._1, inner._2, inner._3, inner._4))
              then
                ok = false
              end
            end
            j = j + 1
          end
        end
      end
      ok
    else
      h.fail("Expected selectionRange JSONArray, got: " + res.string())
      false
    end

  fun _flatten_chain(val': JSONValue): Array[(I64, I64, I64, I64)] =>
    """
    Walk the linked-list { range, parent? } structure and return a flat array
    of (startLine, startChar, endLine, endChar) tuples, innermost first.
    """
    let result: Array[(I64, I64, I64, I64)] = Array[(I64, I64, I64, I64)]
    var current: JSONValue = val'
    while true do
      match current
      | let obj: JSONObject =>
        try
          let sl = JSONNav(obj)("range")("start")("line").as_i64()?
          let sc = JSONNav(obj)("range")("start")("character").as_i64()?
          let el = JSONNav(obj)("range")("end")("line").as_i64()?
          let ec = JSONNav(obj)("range")("end")("character").as_i64()?
          result.push((sl, sc, el, ec))
          current = obj("parent")?
        else
          break
        end
      else
        break
      end
    end
    result

  fun _describe_chain(chain: Array[(I64, I64, I64, I64)]): String val =>
    var s: String val = ""
    for (i, entry) in chain.pairs() do
      s = s + "  [" + i.string() + "] " +
        _range_str(entry._1, entry._2, entry._3, entry._4) + "\n"
    end
    s

  fun _range_str(sl: I64, sc: I64, el: I64, ec: I64): String val =>
    recover val
      "(" + sl.string() + ":" + sc.string() +
      ")-(" + el.string() + ":" + ec.string() + ")"
    end

class \nodoc\ iso _SelectionRangePrimitiveBoundTest is UnitTest
  """
  Regression test for synthesized-constructor end-bleed in SelectionRanges.

  ponyc inserts a synthesized `create` constructor for bare primitives and
  positions its tokens at the start of the next entity. Without the
  SiblingBound cap, ASTSourceSpan would include those tokens when computing
  the primitive's span, inflating the range into the next entity's lines.

  Fixture: `selection_range/_sr_edge_cases.pony`
    line 0: primitive _SrPrimA
    line 1: primitive _SrPrimB

  Cursor at (0, 0) — the `primitive` keyword of `_SrPrimA`.  The innermost
  SelectionRange entry is the `tk_primitive` node.  With the SiblingBound cap
  (max_pos = start of _SrPrimB), the synthesized constructor tokens are
  excluded and the span correctly ends at (0, 18) — the last char of
  `_SrPrimA`.  Without the cap, the span's end would bleed onto line 1.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/primitive_bound"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/_sr_edge_cases.pony",
      [ _SelectionRangeChecker(recover val
          [as _SrCheck: (0, 0, 2, (0, 0, 0, 18))]
        end)])

class \nodoc\ iso _SelectionRangeCrossFileTraitTest is UnitTest
  """
  Regression test for SiblingBound guard 2 (cross-source-file sibling).

  ponyc merges default trait methods into implementing classes. The merged
  node appears as a sibling in tk_members with the trait file's source_file().
  SiblingBound._sibling_pos must return None (guard 2) rather than returning
  the trait-file position as max_pos.

  Fixture: _sr_cross_impl.pony implements _SrCrossTrait from
  _sr_cross_trait.pony.
  sr_own_method is on 1-indexed line 3 of the impl file; the merged
  sr_cross_default is on 1-indexed line 4 of the trait file.
  sr_cross_default.line (4) > sr_own_method.line (3), so guard 1
  (child_pos <= n.position()) does NOT fire; guard 2 fires instead.

  Without guard 2, max_pos would be (line=4, col=3) from the trait file.
  The body token `42` is on impl line 4 at columns 5-6. ep_in_bounds =
  (4, 6) < (4, 3) is false, so the body would be excluded from the method's
  span. The method range would shrink to just the fun header, and the `42`
  token's range (on the next line) would fail the LSP containment check.

  _sr_cross_impl.pony layout (0-indexed):
    line 1: class _SrCrossImpl is _SrCrossTrait
    line 2:   fun sr_own_method(): U32 =>
    line 3:     42                              <- cursor here (3, 4)
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/cross_file_trait"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/_sr_cross_impl.pony",
      [ _SelectionRangeChecker(recover val
          [as _SrCheck: (3, 4, 3, None)]
        end)])

class \nodoc\ iso _SelectionRangeWrittenTypesTest is UnitTest
  """
  A range includes the types that are written, and not those that the compiler
  adds. These have the position of a declaration, which is further up here: the
  type of `inferred` is in the first class, and the constructor's own type is at
  the name of the class. The class ends after its last method, although the
  compiler puts the type of the lambda after it.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/written_types"

  fun apply(h: TestHelper) =>
    let constructor: _SrRange = (4, 2, 9, 13)
    let entity: _SrRange = (3, 0, 12, 5)
    _RunLspChecks(
      h,
      _server,
      "selection_range/_sr_written_types.pony",
      [ _SelectionRangeChainChecker(
          (5, 4), [(5, 4, 5, 16); (5, 4, 5, 37); constructor; entity])
        _SelectionRangeChainChecker(
          (6, 4), [(6, 4, 6, 27); (6, 4, 6, 40); constructor; entity])
        _SelectionRangeChainChecker(
          (8, 4), [(8, 4, 8, 18); constructor; entity])
        _SelectionRangeChainChecker(
          (12, 4), [(12, 4, 12, 5); (11, 2, 12, 5); entity]) ])

class \nodoc\ iso _SelectionRangeTypeArgumentsTest is UnitTest
  """
  Written type arguments are a part of the expression that they are in. The
  copies of them in the type of a variable aren't, and neither is the default
  type argument of a method. The first is at the cursor in `Array[U32]`, and the
  second is in the last method, which has its own range.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/type_arguments"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/_sr_type_arguments.pony",
      [ _SelectionRangeChainChecker(
          (2, 16), [(2, 16, 2, 19); (2, 4, 2, 21); (1, 2, 2, 21)])
        _SelectionRangeChainChecker(
          (6, 6), [(6, 6, 6, 9); (5, 4, 7, 5); (4, 2, 7, 5)])
        _SelectionRangeChainChecker(
          (10, 18), [(10, 18, 10, 21); (10, 4, 10, 22); (9, 2, 14, 7)])
        _SelectionRangeChainChecker(
          (11, 24), [(11, 12, 11, 28); (11, 4, 11, 30); (9, 2, 14, 7)])
        _SelectionRangeChainChecker(
          (17, 21), [(17, 21, 17, 23); (17, 4, 17, 26); (16, 2, 17, 26)])
        _SelectionRangeChainChecker(
          (20, 3), [(20, 2, 20, 41)]) ])

class \nodoc\ iso _SelectionRangeSpecializedMethodTest is UnitTest
  """
  Around a version of a specialized method, the next range is the one of the
  type. The guard has a copy of the type parameter, which isn't a part of the
  method.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/specialized_method"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/_sr_specialized.pony",
      [ _SelectionRangeChainChecker(
          (3, 4), [(3, 4, 3, 5); (1, 2, 3, 5); (0, 0, 16, 5)])
        _SelectionRangeChainChecker(
          (10, 6), [(10, 6, 10, 7); (8, 2, 13, 7); (0, 0, 16, 5)]) ])

class \nodoc\ iso _SelectionRangeLiteralsTest is UnitTest
  """
  The compiler moves the code of a lambda and of an object literal to a type of
  its own. The selection grows from that code to the method that it is written
  in, and the range of the method includes it. A block in a literal has a fold.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/literals"

  fun apply(h: TestHelper) =>
    let entity: _SrRange = (4, 0, 48, 8)
    _RunLspChecks(
      h,
      _server,
      "selection_range/_sr_literals.pony",
      [ _SelectionRangeChainChecker(
          (9, 8), [(9, 8, 9, 9); (7, 4, 13, 5); (5, 2, 13, 5); entity])
        _SelectionRangeChainChecker(
          (18, 10),
          [ (18, 8, 20, 9)
            (17, 6, 21, 19)
            (16, 4, 22, 7)
            (15, 2, 22, 7)
            entity ])
        // The types of the parameters of this lambda aren't written.
        _SelectionRangeChainChecker(
          (41, 6), [(41, 6, 41, 7); (40, 11, 42, 5); (39, 2, 42, 6); entity])
        _SelectionRangeChainChecker(
          (45, 9), [(45, 4, 45, 24); (44, 2, 45, 24); entity])
        // The compiler makes a type for a lambda type too.
        _SelectionRangeChainChecker(
          (5, 24), [(5, 23, 5, 26); (5, 2, 13, 5); entity])
        _DocSymRangeChecker(
          "with_lambda",
          "_SrLiterals",
          (5, 2, 13, 5),
          (5, 6, 5, 17))
        _DocSymRangeChecker(
          "with_object",
          "_SrLiterals",
          (15, 2, 22, 7),
          (15, 6, 15, 17))
        _DocSymRangeChecker(
          "with_inherited",
          "_SrLiterals",
          (24, 2, 28, 7),
          (24, 6, 24, 20))
        _DocSymRangeChecker(
          "with_constructor",
          "_SrLiterals",
          (30, 2, 37, 7),
          (30, 6, 30, 22))
        _DocSymRangeChecker(
          "with_inferred",
          "_SrLiterals",
          (39, 2, 42, 6),
          (39, 6, 39, 19))
        _DocSymRangeChecker(
          "with_partial",
          "_SrLiterals",
          (44, 2, 45, 24),
          (44, 6, 44, 18))
        _FoldingRangeChecker(
          [ (0, 2)     // trait _SrLiteralTrait
            (1, 2)     // inherited
            (4, 48)    // class _SrLiterals
            (5, 11)    // with_lambda
            (7, 11)    // lambda
            (8, 11)    // if
            (15, 21)   // with_object
            (16, 21)   // object
            (17, 21)   // string
            (18, 19)   // lambda
            (24, 27)   // with_inherited
            (25, 27)   // object
            (26, 27)   // own
            (30, 35)   // with_constructor
            (31, 35)   // object
            (33, 35)   // make
            (34, 35)   // if
            (39, 41)   // with_inferred
            (40, 41)   // lambda
            (44, 45)   // with_partial
            (47, 48) ]) ])// _apply

class \nodoc\ iso _SelectionRangeCallsTest is UnitTest
  """
  The selection grows from an argument to all arguments and then to the call
  with its closing bracket. The compiler adds words, such as `this` for a field,
  `create` for the constructor and `val` for `U8`. None of them has a range or
  makes one longer.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/calls"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/_sr_calls.pony",
      [ _SelectionRangeChainChecker(
          (6, 11),
          [ (6, 11, 6, 13)
            (6, 8, 6, 13)
            (6, 4, 6, 14)
            (5, 4, 12, 5)
            (4, 2, 12, 5)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ]
          where exactly = true)
        _SelectionRangeChainChecker(
          (7, 8),
          [ (7, 8, 7, 10)
            (7, 8, 7, 13)
            (7, 4, 7, 14)
            (5, 4, 12, 5)
            (4, 2, 12, 5)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ]
          where exactly = true)
        _SelectionRangeChainChecker(
          (8, 21),
          [ (8, 21, 8, 23)
            (8, 8, 8, 23)
            (8, 4, 8, 24)
            (5, 4, 12, 5)
            (4, 2, 12, 5)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ]
          where exactly = true)
        _SelectionRangeChainChecker(
          (11, 10),
          [ (11, 10, 11, 12)
            (11, 10, 11, 16)
            (11, 6, 11, 17)
            (10, 6, 11, 17)
            (9, 4, 12, 5)
            (5, 4, 12, 5)
            (4, 2, 12, 5)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ]
          where exactly = true)
        _SelectionRangeChainChecker(
          (15, 4),
          [ (15, 4, 15, 7)
            (14, 2, 15, 7)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ]
          where exactly = true)
        _SelectionRangeChainChecker(
          (18, 15),
          [ (18, 15, 18, 20)
            (18, 4, 18, 57)
            (17, 2, 18, 57)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ])
        _SelectionRangeChainChecker(
          (18, 43),
          [ (18, 43, 18, 44)
            (18, 24, 18, 55)
            (18, 15, 18, 56)
            (18, 4, 18, 57)
            (17, 2, 18, 57)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ]
          where exactly = true)
        _SelectionRangeChainChecker(
          (20, 29),
          [ (20, 29, 20, 31)
            (20, 26, 20, 31)
            (20, 12, 20, 31)
            (20, 2, 21, 5)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ]
          where exactly = true)
        _SelectionRangeChainChecker(
          (20, 21),
          [ (20, 21, 20, 23)
            (20, 20, 20, 24)
            (20, 15, 20, 24)
            (20, 12, 20, 24)
            (20, 12, 20, 31)
            (20, 2, 21, 5)
            (0, 0, 23, 36)
            (0, 0, 25, 9) ]
          where exactly = true) ])

// (startLine, startChar, endLine, endChar)
type _SrRange is (I64, I64, I64, I64)

class val _SelectionRangeChainChecker
  """
  Validates that the chain for one position has each of the expected ranges, on
  top of the checks of `_SelectionRangeChecker`. If `exactly` is true, it can't
  have any others.
  """
  let _checker: _SelectionRangeChecker
  let _expected: Array[_SrRange] val
  let _exactly: Bool

  new val create(
    position: (I64, I64),
    expected: Array[_SrRange] val,
    exactly: Bool = false)
  =>
    _checker =
      _SelectionRangeChecker(
        recover val
          [as _SrCheck: (position._1, position._2, expected.size(), None)]
        end)
    _expected = expected
    _exactly = exactly

  fun lsp_method(): String =>
    _checker.lsp_method()

  fun lsp_params(): (None | JSONObject) =>
    _checker.lsp_params()

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    var ok = _checker.check(res, h)
    try
      let chain = _checker._flatten_chain((res.result as JSONArray)(0)?)
      for range in _expected.values() do
        var found = false
        for actual in chain.values() do
          if
            (actual._1 == range._1) and (actual._2 == range._2) and
            (actual._3 == range._3) and (actual._4 == range._4)
          then
            found = true
          end
        end
        let message: String val =
          _checker._range_str(range._1, range._2, range._3, range._4) +
          " not in\n" + _checker._describe_chain(chain)
        ok = h.assert_true(found, message) and ok
      end
      if _exactly then
        ok =
          h.assert_eq[USize](
            _expected.size(), chain.size(), _checker._describe_chain(chain)) and
            ok
      end
      ok
    else
      false
    end
