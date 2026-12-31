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
    test(_SelectionRangeLoopsTest.create(server))
    test(_SelectionRangeSpecializedMethodTest.create(server))
    test(_SelectionRangeLiteralsTest.create(server))
    test(_SelectionRangeCallsTest.create(server))
    test(_SelectionRangeExpressionsTest.create(server))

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
          (12, 4), [(12, 4, 12, 5); (11, 2, 12, 5); entity])
        // The range of a capability set without a type includes its `^`.
        _SelectionRangeChainChecker(
          (16, 26), [(16, 26, 16, 32); (16, 17, 16, 32); (16, 4, 16, 51)]) ])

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

class \nodoc\ iso _SelectionRangeLoopsTest is UnitTest
  """
  Around an iterator of a `for` with more than one, the next range is the one of
  the `for`. The compiler puts the iterators in variables, so its tree has no
  tuple.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String =>
    "selection_range/integration/loops"

  fun apply(h: TestHelper) =>
    _RunLspChecks(
      h,
      _server,
      "selection_range/_sr_loops.pony",
      [ // `left`
        _SelectionRangeChainChecker(
          (2, 19),
          [ (2, 19, 2, 23)
            (2, 19, 2, 30)
            (2, 19, 2, 32)
            (2, 4, 4, 7)
            (1, 2, 4, 7)
            (0, 0, 4, 7) ]
          where exactly = true)
        // `right`
        _SelectionRangeChainChecker(
          (2, 34),
          [ (2, 34, 2, 39)
            (2, 34, 2, 46)
            (2, 34, 2, 48)
            (2, 4, 4, 7)
            (1, 2, 4, 7)
            (0, 0, 4, 7) ]
          where exactly = true)
        // `a` in `(a, b)`
        _SelectionRangeChainChecker(
          (2, 9),
          [ (2, 9, 2, 10)
            (2, 8, 2, 14)
            (2, 4, 4, 7)
            (1, 2, 4, 7)
            (0, 0, 4, 7) ]
          where exactly = true) ])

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

class \nodoc\ iso _SelectionRangeExpressionsTest is UnitTest
  """
  A step has a whole expression, also where the compiler adds a call, a name or
  a `None`.
  """
  let _server: _LspTestServer

  new iso create(server: _LspTestServer) =>
    _server = server

  fun name(): String => "selection_range/integration/expressions"

  fun apply(h: TestHelper) =>
    let file: _SrRange = (0, 0, 122, 23)
    let expressions: _SrRange = (2, 0, 29, 30)
    let none: _SrRange = (36, 0, 50, 5)
    let calls: _SrRange = (52, 0, 65, 35)
    let literals: _SrRange = (76, 0, 99, 7)
    let inferred: _SrRange = (101, 0, 109, 46)
    let actor_calls: _SrRange = (67, 0, 74, 38)
    let loops: _SrRange = (111, 0, 117, 7)
    _RunLspChecks(
      h,
      _server,
      "selection_range/expressions.pony",
      [ // the name of a C function in a `use`
        _SelectionRangeChainChecker(
          (0, 5),
          [(0, 5, 0, 11); (0, 4, 0, 43); (0, 0, 0, 43); file]
          where exactly = true)
        // `x` in an `if` without an `else`
        _SelectionRangeChainChecker(
          (6, 19),
          [ (6, 19, 6, 20)
            (6, 19, 6, 24)
            (6, 4, 6, 28)
            (6, 4, 10, 33)
            (5, 2, 10, 33)
            expressions
            file ]
          where exactly = true)
        // `x` in a `while` without an `else`
        _SelectionRangeChainChecker(
          (7, 20),
          [ (7, 20, 7, 21)
            (7, 20, 7, 25)
            (7, 4, 7, 29)
            (6, 4, 10, 33)
            (5, 2, 10, 33)
            expressions
            file ]
          where exactly = true)
        // `x` in a `match` without an `else`
        _SelectionRangeChainChecker(
          (8, 19),
          [ (8, 19, 8, 20)
            (8, 19, 8, 24)
            (8, 12, 8, 24)
            (8, 4, 8, 28)
            (6, 4, 10, 33)
            (5, 2, 10, 33)
            expressions
            file ]
          where exactly = true)
        // `x` in a `try` without an `else` or a `then`
        _SelectionRangeChainChecker(
          (9, 8),
          [ (9, 8, 9, 9)
            (9, 8, 9, 18)
            (9, 4, 9, 22)
            (6, 4, 10, 33)
            (5, 2, 10, 33)
            expressions
            file ]
          where exactly = true)
        // `x` in the `then` of a `try`
        _SelectionRangeChainChecker(
          (10, 24),
          [ (10, 24, 10, 25)
            (10, 24, 10, 29)
            (10, 4, 10, 33)
            (6, 4, 10, 33)
            (5, 2, 10, 33)
            expressions
            file ]
          where exactly = true)
        // `n` in `-n`
        _SelectionRangeChainChecker(
          (13, 6),
          [ (13, 6, 13, 7)
            (13, 5, 13, 7)
            (13, 5, 13, 17)
            (13, 4, 13, 23)
            (12, 2, 13, 23)
            expressions
            file ]
          where exactly = true)
        // `n` in `n * 2`
        _SelectionRangeChainChecker(
          (13, 11),
          [ (13, 11, 13, 12)
            (13, 11, 13, 16)
            (13, 5, 13, 17)
            (13, 4, 13, 23)
            (12, 2, 13, 23)
            expressions
            file ]
          where exactly = true)
        // `s` in `s(0)`, which calls `update`
        _SelectionRangeChainChecker(
          (16, 4),
          [(16, 4, 16, 5); (16, 4, 16, 17); (15, 2, 16, 17); expressions; file]
          where exactly = true)
        // `s` in `s(1)`, which calls `apply`
        _SelectionRangeChainChecker(
          (16, 12),
          [ (16, 12, 16, 13)
            (16, 12, 16, 17)
            (16, 4, 16, 17)
            (15, 2, 16, 17)
            expressions
            file ]
          where exactly = true)
        // a type that `create` is called on
        _SelectionRangeChainChecker(
          (19, 4),
          [ (19, 4, 19, 24)
            (19, 4, 19, 29)
            (19, 4, 19, 31)
            (19, 4, 19, 50)
            (18, 2, 19, 50)
            expressions
            file ]
          where exactly = true)
        // a type with a type argument that `create` is called on
        _SelectionRangeChainChecker(
          (19, 34),
          [ (19, 34, 19, 43)
            (19, 34, 19, 48)
            (19, 34, 19, 50)
            (19, 4, 19, 50)
            (18, 2, 19, 50)
            expressions
            file ]
          where exactly = true)
        // the `[` of an array
        _SelectionRangeChainChecker(
          (22, 12),
          [ (22, 12, 22, 28)
            (22, 4, 22, 28)
            (22, 4, 23, 29)
            (21, 2, 23, 29)
            expressions
            file ]
          where exactly = true)
        // `n` in the first element of an array
        _SelectionRangeChainChecker(
          (22, 14),
          [ (22, 14, 22, 15)
            (22, 14, 22, 19)
            (22, 12, 22, 28)
            (22, 4, 22, 28)
            (22, 4, 23, 29)
            (21, 2, 23, 29)
            expressions
            file ]
          where exactly = true)
        // `n` in the second one
        _SelectionRangeChainChecker(
          (22, 21),
          [ (22, 21, 22, 22)
            (22, 21, 22, 26)
            (22, 12, 22, 28)
            (22, 4, 22, 28)
            (22, 4, 23, 29)
            (21, 2, 23, 29)
            expressions
            file ]
          where exactly = true)
        // `n` in an array with a type
        _SelectionRangeChainChecker(
          (23, 20),
          [ (23, 20, 23, 21)
            (23, 20, 23, 25)
            (23, 12, 23, 29)
            (23, 4, 23, 29)
            (22, 4, 23, 29)
            (21, 2, 23, 29)
            expressions
            file ]
          where exactly = true)
        // `operators` in a partial application
        _SelectionRangeChainChecker(
          (26, 17),
          [ (26, 12, 26, 33)
            (26, 4, 26, 33)
            (25, 2, 26, 33)
            expressions
            file ]
          where exactly = true)
        // `n` in the argument of one
        _SelectionRangeChainChecker(
          (26, 27),
          [ (26, 27, 26, 28)
            (26, 27, 26, 32)
            (26, 12, 26, 33)
            (26, 4, 26, 33)
            (25, 2, 26, 33)
            expressions
            file ]
          where exactly = true)
        // `target`, a captured variable that is called
        _SelectionRangeChainChecker(
          (29, 19),
          [ (29, 19, 29, 25)
            (29, 19, 29, 28)
            (29, 12, 29, 30)
            (29, 4, 29, 30)
            (28, 2, 29, 30)
            expressions
            file ]
          where exactly = true)
        // `x` in a block that ends in a written `None`
        _SelectionRangeChainChecker(
          (40, 19),
          [ (40, 19, 40, 20)
            (40, 19, 40, 27)
            (40, 4, 40, 31)
            (40, 4, 44, 34)
            (39, 2, 44, 34)
            none
            file ]
          where exactly = true)
        // `x` in a last case like that
        _SelectionRangeChainChecker(
          (41, 32),
          [ (41, 32, 41, 33)
            (41, 32, 41, 40)
            (41, 25, 41, 40)
            (41, 12, 41, 40)
            (41, 4, 41, 44)
            (40, 4, 44, 34)
            (39, 2, 44, 34)
            none
            file ]
          where exactly = true)
        // `x` in the `else` of a `try` without a `then`
        _SelectionRangeChainChecker(
          (42, 19),
          [ (42, 19, 42, 20)
            (42, 19, 42, 27)
            (42, 4, 42, 31)
            (40, 4, 44, 34)
            (39, 2, 44, 34)
            none
            file ]
          where exactly = true)
        // `x` in a block that has a `None` of its own
        _SelectionRangeChainChecker(
          (43, 19),
          [ (43, 19, 43, 20)
            (43, 19, 43, 24)
            (43, 19, 43, 30)
            (43, 4, 43, 34)
            (40, 4, 44, 34)
            (39, 2, 44, 34)
            none
            file ]
          where exactly = true)
        // the `)` at the end of a block
        _SelectionRangeChainChecker(
          (44, 29),
          [ (44, 19, 44, 30)
            (44, 4, 44, 34)
            (40, 4, 44, 34)
            (39, 2, 44, 34)
            none
            file ]
          where exactly = true)
        // the `e` of `end`, after a `""`
        _SelectionRangeChainChecker(
          (49, 35),
          [ (49, 12, 49, 38)
            (49, 4, 49, 38)
            (49, 4, 50, 5)
            (48, 2, 50, 5)
            none
            file ]
          where exactly = true)
        // an empty array
        _SelectionRangeChainChecker(
          (53, 25),
          [(53, 25, 53, 27); (53, 2, 53, 27); calls; file]
          where exactly = true)
        // `"a"` in `target("a") = n + 1`
        _SelectionRangeChainChecker(
          (56, 11),
          [ (56, 11, 56, 14)
            (56, 4, 56, 23)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // `n` in that
        _SelectionRangeChainChecker(
          (56, 18),
          [ (56, 18, 56, 19)
            (56, 18, 56, 23)
            (56, 4, 56, 23)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // the name of a C function in a call
        _SelectionRangeChainChecker(
          (57, 5),
          [ (57, 5, 57, 11)
            (57, 4, 57, 30)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // `n` in the arguments of a written constructor call
        _SelectionRangeChainChecker(
          (58, 15),
          [ (58, 15, 58, 16)
            (58, 12, 58, 17)
            (58, 12, 58, 21)
            (58, 4, 58, 21)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // `x` in `x as U8`
        _SelectionRangeChainChecker(
          (59, 12),
          [ (59, 12, 59, 13)
            (59, 12, 59, 19)
            (59, 4, 59, 19)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // `U8` in `x as U8`
        _SelectionRangeChainChecker(
          (59, 17),
          [ (59, 17, 59, 19)
            (59, 12, 59, 19)
            (59, 4, 59, 19)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // `"b"` in `"a" + "b"`, which is one string
        _SelectionRangeChainChecker(
          (60, 18),
          [(60, 4, 60, 21); (56, 4, 63, 39); (55, 2, 63, 39); calls; file]
          where exactly = true)
        // `__loc`
        _SelectionRangeChainChecker(
          (61, 12),
          [ (61, 12, 61, 17)
            (61, 12, 61, 22)
            (61, 12, 61, 24)
            (61, 4, 61, 24)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // a parameter without a type
        _SelectionRangeChainChecker(
          (62, 13),
          [ (62, 13, 62, 14)
            (62, 11, 62, 26)
            (62, 4, 62, 27)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // `array` in a `for`
        _SelectionRangeChainChecker(
          (63, 13),
          [ (63, 13, 63, 18)
            (63, 13, 63, 25)
            (63, 13, 63, 27)
            (63, 4, 63, 39)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // `i` in a `for`
        _SelectionRangeChainChecker(
          (63, 8),
          [ (63, 8, 63, 9)
            (63, 4, 63, 39)
            (56, 4, 63, 39)
            (55, 2, 63, 39)
            calls
            file ]
          where exactly = true)
        // after `if`, in a literal that is copied for each constructor
        _SelectionRangeChainChecker(
          (80, 10),
          [ (80, 8, 80, 33)
            (79, 6, 80, 33)
            (78, 4, 82, 7)
            (77, 2, 82, 7)
            (77, 2, 99, 7)
            literals
            file ]
          where exactly = true)
        // an empty array in a local variable
        _SelectionRangeChainChecker(
          (90, 27),
          [ (90, 27, 90, 29)
            (90, 4, 90, 29)
            (90, 4, 99, 7)
            (89, 2, 99, 7)
            (77, 2, 99, 7)
            literals
            file ]
          where exactly = true)
        // after `}`, in the type of an array
        _SelectionRangeChainChecker(
          (91, 31),
          [ (91, 20, 91, 34)
            (91, 16, 91, 38)
            (91, 4, 91, 38)
            (90, 4, 99, 7)
            (89, 2, 99, 7)
            (77, 2, 99, 7)
            literals
            file ]
          where exactly = true)
        // `Stringable` in an `iftype`
        _SelectionRangeChainChecker(
          (92, 34),
          [ (92, 32, 92, 46)
            (92, 20, 92, 71)
            (92, 4, 92, 71)
            (90, 4, 99, 7)
            (89, 2, 99, 7)
            (77, 2, 99, 7)
            literals
            file ]
          where exactly = true)
        // `true` in an `iftype`
        _SelectionRangeChainChecker(
          (92, 52),
          [ (92, 52, 92, 56)
            (92, 20, 92, 71)
            (92, 4, 92, 71)
            (90, 4, 99, 7)
            (89, 2, 99, 7)
            (77, 2, 99, 7)
            literals
            file ]
          where exactly = true)
        // `U8` in an array in a `for`
        _SelectionRangeChainChecker(
          (93, 17),
          [ (93, 17, 93, 19)
            (93, 13, 93, 26)
            (93, 13, 93, 33)
            (93, 13, 93, 35)
            (93, 4, 93, 47)
            (90, 4, 99, 7)
            (89, 2, 99, 7)
            (77, 2, 99, 7)
            literals
            file ]
          where exactly = true)
        // a parameter without a type. The expected type is written before it.
        _SelectionRangeChainChecker(
          (94, 12),
          [ (94, 12, 94, 13)
            (94, 10, 94, 25)
            (94, 4, 94, 26)
            (90, 4, 99, 7)
            (89, 2, 99, 7)
            (77, 2, 99, 7)
            literals
            file ]
          where exactly = true)
        // after `if`, in an object literal
        _SelectionRangeChainChecker(
          (97, 10),
          [ (97, 8, 97, 33)
            (96, 6, 97, 33)
            (95, 4, 99, 7)
            (90, 4, 99, 7)
            (89, 2, 99, 7)
            (77, 2, 99, 7)
            literals
            file ]
          where exactly = true)
        // the last value of a `match` that gives a variable its type
        _SelectionRangeChainChecker(
          (103, 57),
          [ (103, 57, 103, 60)
            (103, 47, 103, 60)
            (103, 23, 103, 60)
            (103, 15, 103, 64)
            (103, 4, 103, 64)
            (103, 4, 109, 46)
            (102, 2, 109, 46)
            inferred
            file ]
          where exactly = true)
        // the `{` of a lambda without captures
        _SelectionRangeChainChecker(
          (104, 17),
          [ (104, 17, 104, 36)
            (104, 4, 104, 36)
            (103, 4, 109, 46)
            (102, 2, 109, 46)
            inferred
            file ]
          where exactly = true)
        // an object literal without fields
        _SelectionRangeChainChecker(
          (105, 18),
          [ (105, 18, 105, 49)
            (105, 4, 105, 49)
            (103, 4, 109, 46)
            (102, 2, 109, 46)
            inferred
            file ]
          where exactly = true)
        // the body of a `for` with an `else`
        _SelectionRangeChainChecker(
          (106, 31),
          [ (106, 31, 106, 32)
            (106, 31, 106, 39)
            (106, 31, 106, 41)
            (106, 31, 106, 44)
            (106, 4, 106, 59)
            (103, 4, 109, 46)
            (102, 2, 109, 46)
            inferred
            file ]
          where exactly = true)
        // a method with a default type argument
        _SelectionRangeChainChecker(
          (107, 19),
          [ (107, 19, 107, 24)
            (107, 19, 107, 32)
            (107, 19, 107, 36)
            (107, 4, 107, 36)
            (103, 4, 109, 46)
            (102, 2, 109, 46)
            inferred
            file ]
          where exactly = true)
        // `pair` in `pair as (U8, U16)`
        _SelectionRangeChainChecker(
          (108, 16),
          [ (108, 16, 108, 20)
            (108, 16, 108, 33)
            (108, 4, 108, 33)
            (103, 4, 109, 46)
            (102, 2, 109, 46)
            inferred
            file ]
          where exactly = true)
        // `U16` in that
        _SelectionRangeChainChecker(
          (108, 30),
          [ (108, 29, 108, 32)
            (108, 16, 108, 33)
            (108, 4, 108, 33)
            (103, 4, 109, 46)
            (102, 2, 109, 46)
            inferred
            file ]
          where exactly = true)
        // the right side of an operator with joined strings on the left
        _SelectionRangeChainChecker(
          (109, 29),
          [ (109, 29, 109, 37)
            (109, 29, 109, 44)
            (109, 29, 109, 46)
            (109, 4, 109, 46)
            (103, 4, 109, 46)
            (102, 2, 109, 46)
            inferred
            file ]
          where exactly = true)
        // an actor whose `apply` is called
        _SelectionRangeChainChecker(
          (73, 4),
          [ (73, 4, 73, 5)
            (73, 4, 73, 12)
            (73, 4, 74, 38)
            (72, 2, 74, 38)
            (68, 2, 74, 38)
            actor_calls
            file ]
          where exactly = true)
        // an actor that is created
        _SelectionRangeChainChecker(
          (74, 4),
          [ (74, 4, 74, 23)
            (74, 4, 74, 26)
            (74, 4, 74, 35)
            (74, 4, 74, 38)
            (73, 4, 74, 38)
            (72, 2, 74, 38)
            (68, 2, 74, 38)
            actor_calls
            file ]
          where exactly = true)
        // the `_` of a `for`
        _SelectionRangeChainChecker(
          (113, 8),
          [ (113, 8, 113, 9)
            (113, 4, 113, 39)
            (113, 4, 117, 7)
            (112, 2, 117, 7)
            loops
            file ]
          where exactly = true)
        // the variable of a `with`
        _SelectionRangeChainChecker(
          (114, 9),
          [ (114, 9, 114, 14)
            (114, 9, 114, 36)
            (114, 4, 114, 56)
            (113, 4, 117, 7)
            (112, 2, 117, 7)
            loops
            file ]
          where exactly = true)
        // the value of that variable
        _SelectionRangeChainChecker(
          (114, 17),
          [ (114, 17, 114, 36)
            (114, 9, 114, 36)
            (114, 4, 114, 56)
            (113, 4, 117, 7)
            (112, 2, 117, 7)
            loops
            file ]
          where exactly = true)
        // the `(` of a `with` with a tuple
        _SelectionRangeChainChecker(
          (115, 9),
          [ (115, 9, 115, 22)
            (115, 9, 115, 67)
            (115, 4, 117, 7)
            (113, 4, 117, 7)
            (112, 2, 117, 7)
            loops
            file ]
          where exactly = true)
        // a variable in that tuple
        _SelectionRangeChainChecker(
          (115, 10),
          [ (115, 10, 115, 14)
            (115, 9, 115, 22)
            (115, 9, 115, 67)
            (115, 4, 117, 7)
            (113, 4, 117, 7)
            (112, 2, 117, 7)
            loops
            file ]
          where exactly = true)
      ])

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
