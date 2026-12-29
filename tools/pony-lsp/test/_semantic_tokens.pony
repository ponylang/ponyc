use ".."
use "files"
use "json"
use "pony_test"

class \nodoc\ iso _SemanticTokensTest is UnitTest
  fun name(): String => "semantic_tokens/full"

  fun apply(h: TestHelper) =>
    let workspace_dir = Path.join(Path.dir(__loc.file()), "workspace")
    h.expect_action("semantic token refresh")
    _RunLspChecks(
      h,
      _LspTestServer(workspace_dir, h),
      "semantic_tokens/sample.pony",
      [ _CheckTokens
        _RefsChecker(
          34,
          37,
          [ ("sample.pony", 35, 18, 35, 22)
            ("sample.pony", 36, 16, 36, 20) ]
          where include_declaration = false) ])

primitive \nodoc\ _CheckTokens
  fun lsp_method(): String => "textDocument/semanticTokens/full"

  fun lsp_params(): (None | JSONObject) => None

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    try
      let data = JSONNav(res.result)("data").as_array()?
      let actual = Array[String]
      var line: I64 = 0
      var column: I64 = 0
      var i: USize = 0
      while i < data.size() do
        let delta = data(i)? as I64
        line = line + delta
        if delta != 0 then column = 0 end
        column = column + (data(i + 1)? as I64)
        let size = data(i + 2)? as I64
        let kind = data(i + 3)? as I64
        h.assert_eq[I64](0, data(i + 4)? as I64)
        actual.push(
          line.string() + ":" + column.string() + " " + size.string() +
          " " + kind.string())
        i = i + 5
      end
      h.assert_array_eq[String](_expected(), actual)
    else
      h.fail("Expected a full semantic token response")
      false
    end

  fun _expected(): Array[String] =>
    // Line and UTF-16 column, length, and index in the negotiated legend.
    [ "0:6 3 0"  // ref
      "0:10 6 1"  // Sample
      "0:17 1 2"  // A
      "0:20 5 0"  // #read
      "1:6 4 4"  // data
      "1:12 2 1"  // U8
      "3:6 3 0"  // box
      "3:10 4 3"  // take
      "3:15 1 5"  // x
      "3:18 1 2"  // A
      "3:21 1 5"  // a
      "3:24 3 1"  // Any
      "3:28 3 0"  // iso
      "3:33 1 5"  // b
      "3:36 3 1"  // Any
      "3:40 3 0"  // trn
      "3:45 1 5"  // c
      "3:48 3 1"  // Any
      "3:52 3 0"  // ref
      "4:4 1 5"  // d
      "4:7 3 1"  // Any
      "4:11 3 0"  // val
      "4:16 1 5"  // e
      "4:19 3 1"  // Any
      "4:23 3 0"  // box
      "4:28 1 5"  // f
      "4:31 3 1"  // Any
      "4:35 3 0"  // tag
      "4:41 1 2"  // A
      "6:8 8 6"  // refactor
      "7:8 2 6"  // ch
      "7:12 3 1"  // U32
      "8:8 4 6"  // copy
      "8:34 1 2"  // A
      "8:38 1 5"  // x
      "9:8 1 6"  // y
      "9:20 2 1"  // U8
      "9:23 3 0"  // val
      "9:29 4 4"  // data
      "10:4 4 3"  // show
      "10:15 1 5"  // n
      "10:19 1 6"  // y
      "11:4 4 6"  // copy
      "13:6 4 3"  // show
      "13:11 1 5"  // n
      "13:14 2 1"  // U8
      "13:21 4 1"  // None
      "15:6 8 1"  // Resource
      "16:6 6 3"  // create
      "16:18 4 1"  // None
      "17:6 7 3"  // dispose
      "17:19 4 1"  // None
      "19:10 8 1"  // Exercise
      "20:6 4 3"  // loop
      "21:9 7 6"  // dispose
      "21:19 8 1"  // Resource
      "21:31 7 6"  // dispose
      "21:39 7 3"  // dispose
      "22:8 4 6"  // next
      "22:16 3 1"  // U32
      "23:8 1 6"  // n
      "23:13 4 6"  // next
      "23:18 6 3"  // values
      "23:30 1 6"  // n
      "23:32 6 3"  // string
      "25:6 4 1"  // Sets
      "25:11 1 2"  // A
      "25:14 6 0"  // #send*
      "25:22 1 2"  // B
      "25:25 5 0"  // #any*
      "25:32 1 2"  // C
      "25:35 5 0"  // #send
      "25:42 1 2"  // D
      "25:45 4 0"  // #any
      "25:51 1 2"  // E
      "25:54 6 0"  // #alias
      "25:62 1 2"  // F
      "25:65 6 0"  // #share
      "27:10 7 1"  // Lambdas
      "28:6 3 3"  // run
      "29:8 5 6"  // outer
      "29:15 3 1"  // U32
      "30:8 1 6"  // f
      "30:13 3 1"  // U32
      "30:19 3 1"  // U32
      "30:28 1 5"  // a
      "30:31 5 6"  // outer
      "30:41 1 5"  // a
      "30:45 5 4"  // outer
      "31:8 1 6"  // g
      "31:14 1 5"  // b
      "31:17 3 1"  // U32
      "31:23 3 1"  // U32
      "31:30 1 5"  // b
      "32:4 1 6"  // g
      "32:6 1 6"  // f
      "34:32 3 0"  // ref
      "34:36 4 1"  // Demo
      "35:6 5 3"  // array
      "35:12 4 5"  // item
      "35:18 4 1"  // Demo
      "36:8 1 6"  // a
      "36:16 4 1"  // Demo
      "36:22 4 5"  // item
      "37:8 1 6"  // b
      "37:13 4 5"  // item
      "39:10 9 1"  // Buildable
      "40:6 6 3"  // create
      "42:6 5 1"  // Build
      "42:12 1 2"  // T
      "42:15 9 1"  // Buildable
      "42:25 3 0"  // ref
      "43:6 4 3"  // make
      "43:14 1 2"  // T
      "43:19 1 2"  // T
      "43:21 6 3" ]  // create

class \nodoc\ iso _EmptyTokensTest is UnitTest
  fun name(): String => "semantic_tokens/empty"

  fun apply(h: TestHelper) =>
    let dir = Path.join(Path.dir(__loc.file()), "workspace")
    _RunLspChecks(
      h,
      _LspTestServer(dir),
      "semantic_tokens/empty.pony",
      [_CheckEmptyTokens])

primitive \nodoc\ _CheckEmptyTokens
  fun lsp_method(): String => "textDocument/semanticTokens/full"

  fun lsp_params(): (None | JSONObject) => None

  fun check(res: ResponseMessage val, h: TestHelper): Bool =>
    try
      h.assert_eq[USize](0, JSONNav(res.result)("data").as_array()?.size())
    else
      h.fail("Expected an empty array of semantic tokens")
      false
    end

class \nodoc\ iso _SemanticLegendTest is UnitTest
  fun name(): String => "semantic_tokens/legend"

  fun apply(h: TestHelper) ? =>
    let types = JSONArray.push("variable").push("keyword").push("comment")
    let options = JSONObject
      .update("requests", JSONObject.update("full", true))
      .update("formats", JSONArray.push("relative"))
      .update("tokenTypes", types)
      .update("tokenModifiers", JSONArray)
    let legend = _legend(options)
    let provider =
      JSONNav(legend.advertise(JSONObject))("semanticTokensProvider")
    h.assert_true(provider("full").as_bool()?)
    h.assert_false(provider("range").found())
    h.assert_true(legend.refresh)
    let advertised = provider("legend")("tokenTypes").as_array()?
    h.assert_eq[USize](2, advertised.size())
    h.assert_eq[String]("keyword", advertised(0)? as String)
    h.assert_eq[String]("variable", advertised(1)? as String)
    h.assert_eq[I64](0, legend.index("modifier") as I64)
    h.assert_eq[I64](1, legend.index("variable") as I64)
    h.assert_is[None](None, legend.index("method") as None)
    for unsupported in
      [ JSONObject
        options.update("requests", JSONObject.update("range", true))
        options.update("formats", JSONArray)
        options.update("tokenTypes", JSONArray.push("comment")) ].values()
    do
      let disabled = _legend(unsupported)
      h.assert_false(disabled.refresh)
      h.assert_false(
        JSONNav(disabled.advertise(JSONObject))("semanticTokensProvider")
          .found())
    end

  fun _legend(options: JSONObject): SemanticTokenLegend =>
    let capabilities = JSONObject
      .update("textDocument", JSONObject.update("semanticTokens", options))
      .update(
        "workspace",
        JSONObject.update(
          "semanticTokens", JSONObject.update("refreshSupport", true)))
    Client.from(JSONObject.update("capabilities", capabilities)).semantic_tokens
