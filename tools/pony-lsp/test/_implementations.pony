use ".."
use "files"
use "json"
use "pony_test"

type _ImplLocations is Array[(String, I64, I64, I64, I64)] val

class \nodoc\ iso _ImplementationTest is UnitTest
  fun name(): String => "implementation/providers"

  fun apply(h: TestHelper) =>
    let root = Path.join(Path.dir(__loc.file()), "workspace")
    let parent: _ImplLocations =
      [ ("types.pony", 1, 6, 1, 11)
        ("types.pony", 4, 6, 4, 11)
        ("target.pony", 9, 6, 9, 11)
        ("types.pony", 13, 6, 13, 11)
        ("types.pony", 22, 6, 22, 11) ]
    let reads: _ImplLocations =
      [ ("types.pony", 4, 6, 4, 11)
        ("types.pony", 7, 6, 7, 11)
        ("types.pony", 25, 6, 25, 11) ]
    let both: _ImplLocations =
      recover val
        Array[(String, I64, I64, I64, I64)]
          .> concat(parent.values())
          .> push(("types.pony", 7, 6, 7, 11))
          .> push(("types.pony", 25, 6, 25, 11))
      end
    _RunLspChecks(
      h,
      _LspTestServer(root),
      "implementations/target.pony",
      [ _ImplCheck(1, 7, parent)
        _ImplCheck(6, 7, reads)
        _ImplCheck(12, 7, [])
        _ImplCheck(15, 34, parent)
        _ImplCheck(16, 34, [("types.pony", 4, 6, 4, 11)])
        _ImplCheck(17, 36, None)
        _ImplCheck(18, 33, reads)
        _ImplCheck(
          21,
          7,
          [ ("target.pony", 21, 6, 21, 10)
            ("types.pony", 16, 6, 16, 10) ])
        _ImplCheck(24, 5, [("types.pony", 19, 14, 19, 18)])
        _ImplCheck(27, 42, both)
        _ImplCheck(30, 7, [("types.pony", 28, 6, 28, 10)])
        _ImplCheck(
          33,
          7,
          [ ("target.pony", 34, 6, 34, 10)
            ("target.pony", 35, 6, 35, 10) ])
        _ImplCheck(40, 11, [("target.pony", 43, 10, 43, 16)])
        _ImplCheck(
          48,
          6,
          [ ("target.pony", 53, 10, 53, 13)
            ("types.pony", 31, 6, 31, 9) ])
        _ImplCheck(57, 6, [("types.pony", 37, 6, 37, 11)])
        _ImplCheck(1, 2, None)
        _ImplCheck(-1, 0, None)
        _ImplCheck(0, 6, None) ])

class \nodoc\ val _ImplCheck
  let _line: I64
  let _column: I64
  let _expected: (_ImplLocations | None)

  new val create(line: I64, column: I64, expected: (_ImplLocations | None)) =>
    _line = line
    _column = column
    _expected = expected

  fun lsp_method(): String => "textDocument/implementation"

  fun lsp_params(): JSONObject =>
    JSONObject.update(
      "position",
      JSONObject.update("line", _line).update("character", _column))

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    let where': String =
      "line " + _line.string() + ", column " + _column.string()
    if not h.assert_true(res.err is None, where') then return false end
    match \exhaustive\ _expected
    | None => h.assert_true(res.result is None, where')
    | let locations: _ImplLocations =>
      if not h.assert_true(res.result isnt None, where') then return false end
      try
        JSONNav(res.result).as_array()?
        _RefsChecker(_line, _column, locations).check(res, h)
      else
        h.fail("Expected an array at " + where')
        false
      end
    end
