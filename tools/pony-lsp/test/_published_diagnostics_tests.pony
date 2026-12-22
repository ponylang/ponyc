use ws = "../workspace"
use "json"
use "pony_test"

primitive \nodoc\ _PublishedDiagnosticsTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_PublishedDiagnosticsTest)

class \nodoc\ iso _PublishedDiagnosticsTest is UnitTest
  fun name(): String => "published_diagnostics"

  fun apply(h: TestHelper) ? =>
    let some = JSONArray.push("a diagnostic")
    let published: ws.PublishedDiagnostics ref = ws.PublishedDiagnostics
    let show =
      {(diagnostics: JSONArray, uris: Array[String] val, program: String = "/p")
      : ws.ShownDiagnostics
      =>
        ws.ShownDiagnostics(diagnostics, program, uris)
      }
    h.assert_error({() ? => ws.PublishedDiagnostics("/a")? })

    h.assert_array_eq[String](
      [], published.update("/a", show(some, ["x"; "y"])))
    h.assert_eq[USize](1, published("/a")?.diagnostics.size())
    published.update("/b", show(JSONArray, ["z"]))
    published.update("/c", show(some, ["z"], "/q"))
    h.assert_array_eq[String](["/a"], published.paths_for("/p"))
    h.assert_array_eq[String](["/c"], published.paths_for("/q"))
    // A document in the program's directory, with diagnostics from another one.
    published.update("/r/d", show(some, ["w"], "/q"))
    h.assert_array_eq[String](["/r/d"], published.paths_for("/r"))
    published.update("/r/d", show(JSONArray, ["w"], "/r"))
    h.assert_array_eq_unordered[String](["/a"; "/c"], published.paths_in("/"))
    h.assert_array_eq[String]([], published.paths_in("/a"))

    h.assert_array_eq[String](["x"], published.update("/a", show(some, ["y"])))
    h.assert_array_eq[String](
      ["y"], published.update("/a", show(JSONArray, ["x"])))
    h.assert_array_eq[String]([], published.paths_for("/p"))
    h.assert_array_eq[String]([], published.update("/a", show(some, ["y"])))
