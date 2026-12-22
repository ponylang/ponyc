use ws = "../workspace"
use "pony_compiler"
use "pony_test"

primitive \nodoc\ _PublishedDiagnosticsTests is TestList
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_PublishedDiagnosticsTest)
    test(_ProgramErrorsTest)

class \nodoc\ iso _PublishedDiagnosticsTest is UnitTest
  fun name(): String => "published_diagnostics"

  fun apply(h: TestHelper) =>
    let published: ws.PublishedDiagnostics ref = ws.PublishedDiagnostics
    h.assert_array_eq[String]([], published.update("/a", ["x"; "y"]))
    h.assert_array_eq[String]([], published.update("/b", []))
    h.assert_array_eq[String](["/a"], _all(published.paths()))
    h.assert_array_eq[String](["x"], published.update("/a", ["y"; "z"]))
    h.assert_array_eq[String](["y"; "z"], published.update("/a", []))
    h.assert_array_eq[String]([], _all(published.paths()))
    h.assert_array_eq[String]([], published.update("/a", ["y"]))

  fun _all(paths: Iterator[String]): Array[String] =>
    Array[String] .> concat(paths)

class \nodoc\ iso _ProgramErrorsTest is UnitTest
  fun name(): String => "program_errors"

  fun apply(h: TestHelper) =>
    let errors: ws.ProgramErrors ref = ws.ProgramErrors
    let check =
      {ref(
        expected: Array[String] val,
        failed: Array[String] val,
        loc: SourceLoc = __loc)
      =>
        let messages = Array[String]
        for err in errors.errors().values() do messages.push(err.msg) end
        h.assert_array_eq_unordered[String](expected, messages where loc = loc)
        h.assert_array_eq_unordered[String](
          failed, Array[String] .> concat(errors.failed_programs())
          where loc = loc)
      }

    errors.failed(
      "/p", _errors([("/p/a", "1"); ("/p/a", "2"); ("/lib/x", "3")]), "")
    check(["1"; "2"; "3"], ["/p"])
    errors.failed("/q", _errors([("/q/a", "4"); ("/lib/y", "5")]), "")
    check(["1"; "2"; "3"; "4"; "5"], ["/p"; "/q"])

    // Both have errors in `/lib/x`.
    errors.failed("/q", _errors([("/q/a", "4"); ("/lib/x", "6")]), "")
    check(["1"; "2"; "3"; "4"; "6"], ["/p"; "/q"])
    errors.failed("/q", _errors([("/q/a", "7")]), "")
    check(["1"; "2"; "3"; "7"], ["/p"; "/q"])

    // `/lib` compiled by itself, and has another error. The others stay.
    errors.failed("/lib", _errors([("/lib/z", "8")]), "")
    check(["1"; "2"; "3"; "7"; "8"], ["/p"; "/q"; "/lib"])

    // `/r` uses `/lib` and has all files of it.
    errors.failed("/s", _errors([("/lib/x", "9")]), "")
    h.assert_array_eq_unordered[String](
      ["/p"; "/s"], errors.succeeded("/r", ["/r"; "/lib"]))
    check(["1"; "2"; "7"], ["/p"; "/q"; "/s"])

    // Only errors without a file.
    h.assert_eq[String]("", errors.message("/p"))
    errors.failed("/p", _errors([]), "a message")
    h.assert_eq[String]("a message", errors.message("/p"))
    check(["7"], ["/p"; "/q"; "/s"])
    h.assert_array_eq[String]([], errors.succeeded("/q", ["/q"]))
    check([], ["/p"; "/s"])

  fun _errors(
    messages: Array[(String, String)] val)
    : Array[(String, Error)]
  =>
    let errors = Array[(String, Error)]
    for (file, message) in messages.values() do
      errors.push((file, Error.message(message)))
    end
    errors
