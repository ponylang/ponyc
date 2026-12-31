use ".."
use ws = "../workspace"
use "collections"
use "files"
use "json"
use "pony_compiler"
use "pony_test"

primitive \nodoc\ _AwaitingCompilationTests is TestList
  """
  What the client does while a compilation is running, and what later
  compilations change. At the start, the package `b` uses the package `a`, and
  `c` uses neither.
  """
  new make() =>
    None

  fun tag tests(test: PonyTest) =>
    test(_ExpectedPackages)
    let left = "trait Left\n  fun value(): U32 => 1\n"
    let right = "trait Right\n  fun value(): U32 => 2\n"
    let both: String = left + right
    let swapped: String = right + left
    let no_body: String = right + "trait Left\n  fun value(): U32\n"
    let provider = "use \"../a\"\nclass Concrete is Left\n"
    let own: String = provider + "  fun value(): U32 => 3\n"
    let other: String = left + "class Local is Left\n  fun value(): U32 => 5\n"
    _test(
      test,
      "implementation/distinct_owners",
      [ _step({(c) => c.write("a/main.pony", left) }, [])
        _step({(c) => c.write("b/main.pony", own) }, [])
        _step({(c) => c.write("d/main.pony", other) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["null"])
        _step(
          {(c) => c.implementation("a/main.pony", 1, None) },
          ["invalid position"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("d/main.pony") }, ["compile d"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["b/main.pony:2"])
        _step({(c) => c.implementation("d/main.pony", 1) }, ["d/main.pony:3"])
      ])
    _test(
      test,
      "implementation/separate_compilations",
      [ _step({(c) => c.write("a/main.pony", both) }, [])
        _step({(c) => c.write("b/main.pony", own) }, [])
        _step({(c) => c.write("c/main.pony", provider) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step(
          {(c) => c.implementation("a/main.pony", 1) },
          ["b/main.pony:2"; "a/main.pony:1"])
        _step({(c) => c.save("a/main.pony", swapped) }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["empty"])
        _step(
          {(c) => c.implementation("a/main.pony", 3) },
          ["b/main.pony:2"; "a/main.pony:3"])
        _step({(c) => c.close("b/main.pony") }, [])
        _step({(c) => c.set_folders(["a"; "c"]) }, [])
        _step({(c) => c.implementation("a/main.pony", 3) }, ["a/main.pony:3"])
        _step({(c) => c.save("a/main.pony", no_body) }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 3) }, ["empty"])
      ])
    let gives_u32 = "class Match\n  fun value(): U32 => 1\n"
    let gives_string = "class Match\n  fun value(): String => \"\"\n"
    let wants_u32 = "interface Wants\n  fun value(): U32\n"
    let wants_string = "interface Wants\n  fun value(): String\n"
    let user = "use \"../a\"\nuse \"../b\"\nclass User\n"
    let user_again: String = user + "class Again\n"
    _test(
      test,
      "implementation/structural",
      [ _step({(c) => c.write("a/main.pony", wants_u32) }, [])
        _step({(c) => c.write("b/main.pony", gives_u32) }, [])
        _step({(c) => c.write("c/main.pony", user) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        // No compiled program has both types yet.
        _step({(c) => c.implementation("a/main.pony", 1) }, ["empty"])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["b/main.pony:1"])
        // The program of `c` still has the old interface.
        _step({(c) => c.save("a/main.pony", wants_string) }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["empty"])
        _step({(c) => c.save("b/main.pony", gives_string) }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["empty"])
        _step({(c) => c.save("c/main.pony", user_again) }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["b/main.pony:1"])
        // The program of `c` doesn't have the new file of `b`.
        _step({(c) => c.write("b/more.pony", "primitive More\n") }, [])
        _step({(c) => c.save("b/main.pony", gives_string) }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["empty"])
        _step({(c) => c.save("c/main.pony", user) }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["b/main.pony:1"])
        // It still has the file that `b` no longer has.
        _step({(c) => c.delete("b/more.pony") }, [])
        _step({(c) => c.save("b/main.pony", gives_string) }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["empty"])
      ])
    let gives_default = "trait Gives\n  fun value(): U32 => 1\n"
    let gives_other = "trait Gives\n  fun value(): String => \"\"\n"
    let inherits: String =
      "use \"../a\"\nuse \"../b\"\nclass Match is Gives\n"
    let inherits_again: String = inherits + "class Again\n"
    _test(
      test,
      "implementation/structural_inherited",
      [ _step({(c) => c.write("a/main.pony", wants_u32) }, [])
        _step({(c) => c.write("b/main.pony", gives_other) }, [])
        _step({(c) => c.write("c/main.pony", inherits) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["empty"])
        _step({(c) => c.save("b/main.pony", gives_default) }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("c/main.pony", inherits_again) }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["b/main.pony:1"])
        // `Match` and `Wants` haven't changed, but what `Match` inherits has.
        _step({(c) => c.save("b/main.pony", gives_other) }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["empty"])
      ])
    let middle: String =
      "use \"../a\"\ntrait Mid is Left\n" +
        "trait Other is Left\n  fun value(): U32 => 2\n"
    let children = "use \"../b\"\nclass Child is Mid\nclass Second is Other\n"
    _test(
      test,
      "implementation/removed_intermediate",
      [ _step({(c) => c.write("a/main.pony", left) }, [])
        _step({(c) => c.write("b/main.pony", middle) }, [])
        _step({(c) => c.write("c/main.pony", children) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step(
          {(c) => c.implementation("a/main.pony", 1) },
          ["a/main.pony:1"; "b/main.pony:3"])
        _step({(c) => c.close("b/main.pony") }, [])
        _step({(c) => c.set_folders(["a"; "c"]) }, [])
        _step({(c) => c.implementation("a/main.pony", 1) }, ["a/main.pony:1"])
      ])
    _guard_test(
      test,
      "implementation/qualified_guards",
      "primitive Item\n",
      "primitive Item\n")
    _guard_test(
      test,
      "implementation/alias_guards",
      "type Item is U8\n",
      "type Item is U16\n")
    let text = _AwaitingSource()
    let bad = _AwaitingSource("fun bad() => missing")
    let added = _AwaitingSource("fun added(): U8 => 1")
    let mismatch = _AwaitingSource("fun bad(): String => U8(1)")
    let lib = "primitive Lib\n"
    let more = "primitive More\n  fun f() => missing\n"
    let uses_lib: String =
      "use \"../a\"\n" + _AwaitingSource("fun f() => Lib")
    let self: String =
      text + "interface Self\n  fun me(): Self box => this\n"
    let self_bad: String = self + "\nprimitive P\n  fun bad() => error\n"
    let uses_a: String = "use \"../a\"\n" + text
    let uses_self: String = "use \"../a\"\n" + text + "struct S is Self\n"
    let uses_d: String = "use \"d\"\n" + text
    let uses_empty: String = "use \"../empty\"\n" + text

    _test(
      test,
      "opened/other_package",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.symbols("c/main.pony") }, ["symbols c: Main.create"])
      ])
    _test(
      test,
      "opened/used_package",
      [ _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.open("a/main.pony") }, [])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.symbols("a/main.pony") }, ["symbols a: Main.create"])
      ])
    _test(
      test,
      "opened/failed_package",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("a/more.pony") }, [])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
      ])
    _test(
      test,
      "opened/new_file",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.write("a/new.pony", "primitive New\n") }, [])
        _step({(c) => c.open("a/new.pony") }, [])
        _step({(c) => c.finish() }, ["compile a"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "opened/closed_again",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "opened/other_closed",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("b/main.pony") }, [])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.close("b/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
      ])
    _test(
      test,
      "opened/one_of_two_closed",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.open("c/main%2Epony") }, [])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
      ])
    _test(
      test,
      "opened/failed_other_package",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["errors a/main.pony"; "compile c"])
      ])

    _test(
      test,
      "saved/new_text",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.save("a/main.pony", added) }, [])
        _step({(c) => c.finish() }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step(
          {(c) => c.symbols("a/main.pony") },
          ["symbols a: Main.create.added"])
      ])
    _test(
      test,
      "saved/same_text",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.save("a/main.pony", text) }, [])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "saved/without_text",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step(
          {(c) => c.save("a/main.pony", text where send_text = false) }, [])
        _step({(c) => c.finish() }, ["compile a"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "saved/fixed",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.save("a/main.pony", text) }, [])
        _step({(c) => c.finish() }, ["errors a/main.pony"; "compile a"])
        _step({(c) => c.finish() }, ["no errors a/main.pony"])
      ])
    _test(
      test,
      "saved/closed",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.save("a/main.pony", added) }, [])
        _step({(c) => c.close("a/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile a"])
      ])
    _test(
      test,
      "saved/two_files",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.save("a/main.pony", bad) }, [])
        _step({(c) => c.save("a/more.pony", lib) }, [])
        _step({(c) => c.finish() }, ["compile a"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
      ])
    _test(
      test,
      "saved/again",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.save("a/main.pony", added) }, [])
        _step({(c) => c.save("c/main.pony", added) }, [])
        _step({(c) => c.finish() }, ["compile a"])
        _step({(c) => c.save("a/main.pony", text) }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, ["compile a"])
      ])
    _test(
      test,
      "saved/several_packages",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.save("a/main.pony", added) }, [])
        _step({(c) => c.save("b/main.pony", added) }, [])
        _step({(c) => c.save("c/main.pony", added) }, [])
        _step(
          {(c) => c.finish_all() }, ["compile a"; "compile b"; "compile c"])
      ])
    _test(
      test,
      "saved/then_opened",
      [ _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.open("a/main.pony") }, [])
        _step({(c) => c.save("a/main.pony", added) }, [])
        _step({(c) => c.open("a/main%2Epony") }, [])
        _step({(c) => c.finish() }, ["compile a"])
      ])

    _test(
      test,
      "tokens/refresh_batch",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.open("b/main.pony") }, [])
        _step({(c) => c.tokens("b/main.pony") }, [])
        _step({(c) => c.tokens("c/main.pony") }, [])
        _step({(c) => c.symbols("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step(
          {(c) => c.finish() },
          ["compile b"; "tokens 2 [1,6,6,0,0]"; "symbols c: Main.create"])
        _step(
          {(c) => c.finish() },
          ["refresh"; "tokens 1 [2,6,6,0,0]"])
      ] where refresh = true)
    _test(
      test,
      "tokens/dropped_last",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.save("c/main.pony", text) }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.set_folders(["a"]) }, [])
        _step({(c) => c.finish() }, ["refresh"])
      ] where refresh = true)
    _test(
      test,
      "tokens/deleted_file",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.delete("a/main.pony") }, [])
        _step(
          {(c) => c.save("a/extra.pony", "primitive Extra\n") },
          ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.tokens("a/main.pony") }, ["tokens 1 null"])
        _step({(c) => c.symbols("a/main.pony") }, ["symbols a:"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.tokens("a/main.pony") }, ["tokens 3 [1,6,6,0,0]"])
        _step({(c) => c.symbols("a/main.pony") }, ["symbols a: Main.create"])
      ])
    _test(
      test,
      "tokens/two_files",
      [ _step({(c) => c.write("a/extra.pony", "primitive Extra\n") }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("a/extra.pony") }, [])
        _step({(c) => c.tokens("a/main.pony") }, [])
        _step({(c) => c.tokens("a/extra.pony") }, [])
        _step(
          {(c) => c.finish() },
          ["tokens 1 [1,6,6,0,0]"; "tokens 2 []"])
      ])
    let mixed =
      "actor Main\r  new create(env: Env) => None\r\n  fun more() => None\n"
    _test(
      test,
      "tokens/open_save_failure",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.tokens("a/main.pony") }, [])
        _step({(c) => c.tokens("a/main.pony") }, [])
        _step(
          {(c) => c.finish() },
          ["tokens 1 [1,6,6,0,0]"; "tokens 2 [1,6,6,0,0]"])
        _step({(c) => c.save("a/main.pony", mixed) }, ["compile a"])
        _step({(c) => c.tokens("a/main.pony") }, [])
        _step({(c) => c.finish() }, ["tokens 3 [1,6,6,0,0,1,6,4,0,0]"])
        _step({(c) => c.save("a/main.pony", bad) }, ["compile a"])
        _step({(c) => c.tokens("a/main.pony") }, [])
        _step({(c) => c.finish() }, ["errors a/main.pony"; "tokens 4 null"])
        _step({(c) => c.tokens("a/main.pony") }, ["tokens 5 null"])
      ])

    _test(
      test,
      "symbols/success",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.symbols("a/main.pony") }, [])
        _step({(c) => c.finish() }, ["symbols a: Main.create"])
      ])
    _test(
      test,
      "symbols/failure",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.symbols("a/main.pony") }, [])
        _step({(c) => c.finish() }, ["errors a/main.pony"; "symbols a:"])
      ])
    _test(
      test,
      "symbols/failed_before",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.symbols("a/main.pony") }, ["symbols a:"])
      ])
    _test(
      test,
      "symbols/next_compilation",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.symbols("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, ["symbols c: Main.create"])
      ])
    _test(
      test,
      "symbols/earlier_result",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("a/main.pony", added) }, ["compile a"])
        _step({(c) => c.symbols("a/main.pony") }, ["symbols a: Main.create"])
      ])
    _test(
      test,
      "symbols/closed",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.symbols("a/main.pony") }, [])
        _step({(c) => c.close("a/main.pony") }, [])
        _step({(c) => c.finish() }, ["symbols a: none"])
      ])

    _test(
      test,
      "errors/two_programs",
      [ _step({(c) => c.write("a/main.pony", mismatch) }, [])
        _step({(c) => c.write("c/main.pony", mismatch) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step(
          {(c) => c.finish() },
          ["2 errors a/main.pony"; "2 errors unsigned.pony"])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step(
          {(c) => c.finish() },
          ["2 errors c/main.pony"; "4 errors unsigned.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step(
          {(c) => c.finish() },
          ["no errors a/main.pony"; "2 errors unsigned.pony"; "compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("c/main.pony", text) }, ["compile c"])
        _step(
          {(c) => c.finish() },
          ["no errors c/main.pony"; "no errors unsigned.pony"])
      ])
    _test(
      test,
      "errors/fixed_in_used_package",
      [ _step({(c) => c.write("b/main.pony", uses_lib) }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, ["errors b/main.pony"])
        _step({(c) => c.save("a/main.pony", text + lib) }, ["compile a"])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.finish() }, ["no errors b/main.pony"])
      ])
    _test(
      test,
      "errors/fixed_in_broken_package",
      [ _step({(c) => c.write("b/main.pony", uses_lib) }, [])
        _step({(c) => c.write("a/more.pony", more) }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step(
          {(c) => c.finish() }, ["errors a/more.pony"; "errors b/main.pony"])
        _step({(c) => c.save("a/main.pony", text + lib) }, ["compile a"])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.finish() }, ["no errors b/main.pony"])
      ])
    _test(
      test,
      "errors/in_used_package",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, ["no errors a/main.pony"; "compile b"])
        _step({(c) => c.symbols("b/main.pony") }, [])
        _step({(c) => c.finish() }, ["symbols b: Main.create"])
      ])
    _test(
      test,
      "errors/save_failed",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.save("a/main.pony", bad) }, ["compile a"])
        _step({(c) => c.finish() }, ["errors a/main.pony"; "compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, ["no errors a/main.pony"; "compile c"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "errors/save_compiled_by_user",
      [ _step({(c) => c.write("c/main.pony", uses_lib) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.write("a/main.pony", text + lib) }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.save("a/main.pony", text + lib) }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, ["no errors c/main.pony"])
      ])
    _test(
      test,
      "errors/reported_twice",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("b/main.pony", "actor") }, ["compile b"])
        _step({(c) => c.finish() }, ["errors b/main.pony"; "compile a"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "errors/message_once",
      [ _step({(c) => c.write("c/main.pony", uses_empty) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["message"; "errors c/main.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("c/main.pony", uses_empty) }, ["compile c"])
        _step({(c) => c.finish() }, ["message"])
      ])
    _test(
      test,
      "errors/new_message",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.delete("c/main.pony") }, [])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, ["no errors c/main.pony"; "message"])
        _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
      ])
    _test(
      test,
      "errors/caused_by_user",
      [ _step({(c) => c.write("a/main.pony", self) }, [])
        _step({(c) => c.write("c/main.pony", uses_self) }, [])
        _step({(c) => c.write("d/main.pony", uses_self) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step(
          {(c) => c.finish() },
          ["errors a/main.pony"; "2 errors c/main.pony"])
        _step({(c) => c.open("d/main.pony") }, ["compile d"])
        _step(
          {(c) => c.finish() },
          ["2 errors a/main.pony"; "2 errors d/main.pony"])
        // `b` uses `a` too, and compiles. The errors come back when the
        // programs that have them are compiled again.
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step(
          {(c) => c.finish_all() },
          [ "no errors a/main.pony"
            "no errors c/main.pony"
            "no errors d/main.pony"
            "compile c"
            "compile d"
            "errors a/main.pony"
            "2 errors c/main.pony"
            "2 errors a/main.pony"
            "2 errors d/main.pony" ])
      ])
    _test(
      test,
      "errors/caused_by_user_package_failed",
      [ _step({(c) => c.write("a/main.pony", self_bad) }, [])
        _step({(c) => c.write("c/main.pony", uses_self) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step(
          {(c) => c.finish() },
          ["errors a/main.pony"; "2 errors c/main.pony"])
        // Not main.pony, because opening it can change the URI of its errors.
        _step({(c) => c.open("a/more.pony") }, ["compile a"])
        _step({(c) => c.finish() }, ["3 errors a/main.pony"])
        _step({(c) => c.save("b/main.pony", text) }, ["compile b"])
        _step({(c) => c.finish_all() }, ["compile a"; "compile c"])
      ])
    _test(
      test,
      "folders/added_after_open",
      [ _step({(c) => c.write("c/main.pony", uses_d) }, [])
        _step({(c) => c.write("d/main.pony", text) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"; "errors d"])
        _step({(c) => c.set_folders([""], [("c", "")]) }, ["compile c"])
        _step({(c) => c.finish() }, ["no errors c/main.pony"; "no errors d"])
        _step({(c) => c.set_folders([""], [("c", "")]) }, [])
        // Another directory instead of the first one.
        _step({(c) => c.set_folders([""], [("c", "empty")]) }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"; "errors d"])
      ])
    _test(
      test,
      "folders/added_during_compilation",
      [ _step({(c) => c.write("c/main.pony", uses_d) }, [])
        _step({(c) => c.write("d/main.pony", text) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.set_folders([""], [("c", "")]) }, [])
        _step({(c) => c.symbols("c/main.pony") }, [])
        _step(
          {(c) => c.finish() },
          ["errors c/main.pony"; "errors d"; "compile c"])
        _step(
          {(c) => c.finish() },
          ["no errors c/main.pony"; "no errors d"; "symbols c: Main.create"])
      ])
    _test(
      test,
      "folders/added_after_close",
      [ _step({(c) => c.write("c/main.pony", uses_d) }, [])
        _step({(c) => c.write("d/main.pony", text) }, [])
        // Not main.pony, because closing it can change the URI of its errors.
        _step({(c) => c.open("c/more.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"; "errors d"])
        _step({(c) => c.close("c/more.pony") }, [])
        _step({(c) => c.set_folders([""], [("c", "")]) }, ["compile c"])
        _step({(c) => c.finish() }, ["no errors c/main.pony"; "no errors d"])
      ])
    _test(
      test,
      "folders/added_while_closed_package_compiles",
      [ _step({(c) => c.write("c/main.pony", uses_d) }, [])
        _step({(c) => c.write("d/main.pony", text) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.set_folders([""], [("c", "")]) }, [])
        _step(
          {(c) => c.finish() },
          ["errors c/main.pony"; "errors d"; "compile c"])
        _step({(c) => c.finish() }, ["no errors c/main.pony"; "no errors d"])
      ])
    _test(
      test,
      "folders/changed_while_closed",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.set_folders([""], [("c", "")]) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        // Once is enough.
        _step({(c) => c.finish() }, [])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.open("c/main.pony") }, [])
      ])
    _test(
      test,
      "folders/changed_while_closed_then_fails",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.set_folders([""], [("c", "")]) }, [])
        _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.open("c/main.pony") }, [])
      ])
    _test(
      test,
      "folders/changed_then_compiled_by_user",
      [ _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.set_folders([""], [("a", "")]) }, [])
        _step({(c) => c.save("b/main.pony", uses_a) }, ["compile b"])
        _step({(c) => c.finish() }, [])
        // It was compiled with b after the change.
        _step({(c) => c.open("a/main.pony") }, [])
      ])
    _test(
      test,
      "folders/changed_while_user_compiles",
      [ _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("b/main.pony", uses_a) }, ["compile b"])
        _step({(c) => c.set_folders([""], [("a", "")]) }, [])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
      ])
    _test(
      test,
      "folders/changed_while_open",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.set_folders([""], [("c", "")]) }, ["compile c"])
      ])
    _test(
      test,
      "folders/changed_during_successful_compilation",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.set_folders([""], [("c", "")]) }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "folders/message_once",
      [ _step({(c) => c.write("c/main.pony", uses_empty) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["message"; "errors c/main.pony"])
        _step({(c) => c.set_folders([""], [("c", "")]) }, ["compile c"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "folders/removed",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("c/main.pony", bad) }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.set_folders(["a"]) }, ["no errors c/main.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.set_folders([""]) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
      ])
    _test(
      test,
      "folders/removed_during_compilation",
      [ _step({(c) => c.save("c/main.pony", bad) }, ["compile c"])
        _step({(c) => c.save("c/main.pony", bad) }, [])
        _step({(c) => c.set_folders(["a"]) }, [])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
      ])
    _test(
      test,
      "folders/removed_with_open_document",
      [ _step({(c) => c.write("c/main.pony", uses_d) }, [])
        _step({(c) => c.write("d/main.pony", text) }, [])
        _step({(c) => c.set_folders([""], [("c", "")]) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        // It isn't compiled without its dependencies.
        _step({(c) => c.set_folders(["a"]) }, [])
        _step({(c) => c.save("c/main.pony", uses_d) }, ["compile c"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "folders/removed_then_closed",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.set_folders(["a"]) }, [])
        _step({(c) => c.set_folders(["b"]) }, [])
        _step({(c) => c.close("c/main.pony") }, ["no errors c/main.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "folders/removed_after_save",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.set_folders(["b"]) }, [])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.finish() }, ["no errors a/main.pony"])
      ])
    _test(
      test,
      "folders/removed_with_errors_in_open_document",
      [ _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("a/main.pony") }, [])
        _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.save("b/main.pony", uses_a) }, ["compile b"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
        _step({(c) => c.close("b/main.pony") }, [])
        _step(
          {(c) => c.set_folders(["a"]) },
          ["no errors a/main.pony"; "compile a"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
      ])
    _test(
      test,
      "folders/removed_while_another_compiles",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/more.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.close("c/more.pony") }, [])
        _step({(c) => c.save("a/main.pony", bad) }, ["compile a"])
        _step({(c) => c.save("b/main.pony", text) }, [])
        _step({(c) => c.finish() }, ["errors a/main.pony"; "compile b"])
        // c is waiting to be compiled again here.
        _step({(c) => c.set_folders(["a"; "b"]) }, ["no errors c/main.pony"])
        _step({(c) => c.save("b/main.pony", bad) }, [])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.finish() }, ["errors b/main.pony"; "compile a"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "folders/removed_while_another_fails",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/more.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.close("c/more.pony") }, [])
        _step({(c) => c.save("a/main.pony", bad) }, ["compile a"])
        _step({(c) => c.set_folders(["a"]) }, ["no errors c/main.pony"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
      ])
    _test(
      test,
      "folders/symbols_of_outdated",
      [ _step({(c) => c.write("c/main.pony", uses_d) }, [])
        _step({(c) => c.write("d/main.pony", text) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"; "errors d"])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.set_folders([""], [("c", "")]) }, [])
        _step({(c) => c.symbols("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step(
          {(c) => c.finish() },
          ["no errors c/main.pony"; "no errors d"; "symbols c: Main.create"])
      ])
    ifdef not windows then
      // On Windows, the server doesn't resolve symlinks.
      _test(
        test,
        "folders/link_removed",
        [ _step({(c) => c.link("l", "c") }, [])
          _step({(c) => c.write("c/main.pony", bad) }, [])
          _step({(c) => c.set_folders(["l"]) }, [])
          _step({(c) => c.open("c/more.pony") }, ["compile c"])
          _step({(c) => c.finish() }, ["errors l/main.pony"])
          _step(
            {(c) => c.set_folders([""]) },
            ["no errors l/main.pony"; "errors c/main.pony"])
        ])
    end
    _test(
      test,
      "folders/never_in_folder",
      [ _step({(c) => c.set_folders(["a"]) }, [])
        _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/more.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.close("c/more.pony") }, [])
        _step({(c) => c.set_folders(["b"]) }, [])
      ])
    _test(
      test,
      "folders/outdated_by_used_package",
      [ _step({(c) => c.write("b/main.pony", bad) }, [])
        _step({(c) => c.write("c/main.pony", "use \"../b\"\n" + text) }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, ["errors b/main.pony"])
        _step({(c) => c.write("b/main.pony", text) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.set_folders([""], [("b", "")]) }, [])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, ["no errors b/main.pony"])
      ])
    _test(
      test,
      "settings/open",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.change_settings() }, ["compile c"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "settings/two_open",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.open("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.change_settings() }, [])
        _step({(c) => c.finish_all() }, ["compile a"; "compile c"])
      ])
    _test(
      test,
      "settings/closed",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.change_settings() }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
      ])
    _test(
      test,
      "settings/folder_removed",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.close("c/main.pony") }, [])
        _step({(c) => c.set_folders(["a"]) }, [])
        _step({(c) => c.change_settings() }, [])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "settings/folder_removed_while_open",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.set_folders(["a"]) }, [])
        _step({(c) => c.change_settings() }, ["compile c"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "settings/closed_with_errors",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/more.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.close("c/more.pony") }, [])
        _step({(c) => c.change_settings() }, ["compile c"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "rechecks/after_saves",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.save("b/main.pony", text) }, [])
        _step({(c) => c.save("c/main.pony", text) }, [])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, ["no errors c/main.pony"])
      ])
    _test(
      test,
      "rechecks/both_saved",
      [ _step({(c) => c.save("a/main.pony", bad) }, ["compile a"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
        _step({(c) => c.save("c/main.pony", bad) }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"; "compile a"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "rechecks/compiled_meanwhile",
      [ _step({(c) => c.write("a/main.pony", bad) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
        _step({(c) => c.save("c/main.pony", text) }, ["compile c"])
        _step({(c) => c.open("b/main.pony") }, [])
        _step({(c) => c.write("a/main.pony", text) }, [])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.finish() }, ["no errors a/main.pony"])
      ])
    _test(
      test,
      "rechecks/two_saved_in_program",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.save("a/main.pony", text) }, [])
        _step({(c) => c.save("b/main.pony", uses_a) }, [])
        _step({(c) => c.finish() }, ["errors c/main.pony"; "compile a"])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.write("d/main.pony", text) }, [])
        _step({(c) => c.open("d/main.pony") }, ["compile d"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "rechecks/saved_meanwhile",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.save("b/main.pony", text) }, [])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.save("c/main.pony", bad) }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "rechecks/once",
      [ _step({(c) => c.write("c/main.pony", bad) }, [])
        _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.save("b/main.pony", text) }, [])
        _step({(c) => c.finish() }, ["compile b"])
        _step({(c) => c.symbols("c/main.pony") }, [])
        _step({(c) => c.finish() }, ["compile c"])
        _step({(c) => c.finish() }, ["symbols c:"])
        _step({(c) => c.open("a/main.pony") }, [])
        _step({(c) => c.write("d/main.pony", text) }, [])
        _step({(c) => c.open("d/main.pony") }, ["compile d"])
        _step({(c) => c.finish() }, [])
      ])
    _test(
      test,
      "errors/deleted_program",
      [ _step({(c) => c.open("c/main.pony") }, ["compile c"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("c/main.pony", bad) }, ["compile c"])
        _step({(c) => c.finish() }, ["errors c/main.pony"])
        _step({(c) => c.tokens("c/main.pony") }, ["tokens 1 null"])
        _step({(c) => c.delete("c") }, [])
        _step({(c) => c.save("a/main.pony", text) }, ["compile a"])
        _step({(c) => c.finish() }, ["no errors c/main.pony"])
        _step({(c) => c.tokens("c/main.pony") }, ["tokens 2 null"])
      ])
    _test(
      test,
      "errors/opened_again",
      [ _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.save("a/main.pony", bad) }, ["compile a"])
        _step({(c) => c.finish() }, ["errors a/main.pony"])
        _step({(c) => c.open("a/main%2Epony") }, ["errors a/main%2Epony"])
      ])

  fun tag _guard_test(
    test: PonyTest,
    name: String,
    first: String,
    second: String)
  =>
    let base: String =
      "use l = \"../c\"\nuse r = \"../d\"\ntrait Base[A]\n" +
        "  fun kind(): U32 => 1\n"
    let l = "  fun kind(): U32 iftype A <: l.Item => 2\n"
    let r = "  fun kind(): U32 iftype A <: r.Item => 3\n"
    let pick: String =
      "  fun pick[B: #any*](): U32 => 10\n" +
        "  fun pick[B: #any*](): U32 iftype B <: #share => 12\n" +
        "  fun pick[B: #any*](): U32 iftype B <: #send => 11\n"
    let before: String = base + l + r + pick
    let after: String = base + r + l + "\n" + pick
    let child: String =
      "use \"../a\"\nuse l = \"../c\"\nclass Child[A] is Base[A]\n" +
        "  fun kind(): U32 iftype A <: l.Item => 4\n"
    _test(
      test,
      name,
      [ _step({(c) => c.write("c/main.pony", first) }, [])
        _step({(c) => c.write("d/main.pony", second) }, [])
        _step({(c) => c.write("a/main.pony", before) }, [])
        _step({(c) => c.write("b/main.pony", child) }, [])
        _step({(c) => c.open("a/main.pony") }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step({(c) => c.open("b/main.pony") }, ["compile b"])
        _step({(c) => c.finish() }, [])
        _step(
          {(c) => c.implementation("a/main.pony", 3) },
          ["a/main.pony:3"; "a/main.pony:5"; "b/main.pony:3"])
        _step({(c) => c.save("a/main.pony", after) }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step(
          {(c) => c.implementation("a/main.pony", 3) },
          ["a/main.pony:3"; "a/main.pony:4"; "b/main.pony:3"])
        _step(
          {(c) => c.implementation("a/main.pony", 7) },
          ["a/main.pony:7"; "a/main.pony:8"; "a/main.pony:9"])
        _step({(c) => c.save("a/main.pony", before) }, ["compile a"])
        _step({(c) => c.finish() }, [])
        _step(
          {(c) => c.implementation("a/main.pony", 3) },
          ["a/main.pony:3"; "a/main.pony:5"; "b/main.pony:3"])
      ])

  fun tag _test(
    test: PonyTest,
    name: String,
    steps: Array[_AwaitingStep] val,
    refresh: Bool = false)
  =>
    test(WsTest(_AwaitingCompilationTest(name, steps, refresh)))

  fun tag _step(
    action: {(_AwaitingClient ref)} val,
    expected: Array[String] val)
    : _AwaitingStep
  =>
    _AwaitingStep(action, expected)

primitive \nodoc\ _AwaitingSource
  fun apply(member: String = ""): String =>
    "actor Main\n  new create(env: Env) =>\n    None\n  " + member + "\n"

class \nodoc\ val _AwaitingStep
  let action: {(_AwaitingClient ref)} val
  let expected: Array[String] val

  new val create(
    action': {(_AwaitingClient ref)} val,
    expected': Array[String] val)
  =>
    action = action'
    expected = expected'

class \nodoc\ iso _AwaitingCompilationTest is WsUnitTest
  """
  Does each step, and checks what the server does after it.
  """
  let _name: String
  let _steps: Array[_AwaitingStep] val
  let _refresh: Bool

  new iso create(
    name': String,
    steps: Array[_AwaitingStep] val,
    refresh: Bool)
  =>
    _refresh = refresh
    _name = name'
    _steps = steps

  fun name(): String => "awaiting_compilation/" + _name

  fun setup_workspace(builder: WorkspaceBuilder) =>
    let text = _AwaitingSource()
    builder.dir("a").file("main.pony", text)
    builder.dir("b").file("main.pony", "use \"../a\"\n" + text)
    builder.dir("c").file("main.pony", text)
    builder.dir("d")
    builder.dir("empty")

  fun apply(dir: FilePath, h: TestHelper) ? =>
    h.long_test(60_000_000_000)
    let root = dir.canonical()?
    let folders = ws.WorkspaceFolders(FileAuth(h.env.root), [root.path])
    _AwaitingClient(h, root, folders, _steps, _refresh)

actor \nodoc\ _AwaitingClient is (Channel & RequestSender & LspCompiler)
  """
  A client, and a compiler that compiles at once but keeps the result until a
  step finishes the compilation.
  """
  let _h: TestHelper
  let _root: FilePath
  let _manager: ws.WorkspaceManager
  let _steps: Array[_AwaitingStep] val
  let _seen: Array[String] = Array[String]
  let _shown: Map[String, String] = Map[String, String]
  let _requests: Map[I64, String] = Map[I64, String]
  var _step: USize = 0
  var _run: USize = 0
  var _finish_all: Bool = false
  var _held:
    ( (FilePath, (Program val | Array[Error val] val), CompilerNotify tag)
    | None ) = None

  new create(
    h: TestHelper,
    root: FilePath,
    folders: ws.WorkspaceFolders,
    steps: Array[_AwaitingStep] val,
    refresh: Bool = false)
  =>
    _h = h
    _root = root
    _steps = steps
    let tokens' = JSONObject
      .update("requests", JSONObject.update("full", true))
      .update("formats", JSONArray.push("relative"))
      .update("tokenTypes", JSONArray.push("method"))
      .update("tokenModifiers", JSONArray)
    let client =
      JSONObject.update(
        "capabilities",
        JSONObject
          .update(
            "workspace",
            JSONObject.update(
              "semanticTokens", JSONObject.update("refreshSupport", refresh)))
          .update(
            "textDocument",
            JSONObject
              .update("publishDiagnostics", JSONObject)
              .update("semanticTokens", tokens')))
    _manager =
      ws.WorkspaceManager(
        FileAuth(h.env.root), this, this, Client.from(client), this)
    _manager.set_folders(folders, [])
    _start_step()

  fun ref write(file: String, text: String) =>
    try
      with f = File(_root.join(file)?) do
        f.set_length(0)
        _h.assert_true(f.write(text), file)
      end
    else
      _h.fail("can't write " + file)
    end

  fun ref link(path: String, target: String) =>
    _h.assert_true(_path(target).symlink(_path(path)), path)

  fun ref delete(path: String) =>
    try
      _h.assert_true(_root.join(path)?.remove(), path)
    else
      _h.fail("can't delete " + path)
    end

  fun ref set_folders(
    dirs: Array[String] val,
    dependencies: Array[(String, String)] val = [])
  =>
    """
    Set the workspace folders. `dependencies` has packages, each with the
    directory that has the packages it uses.
    """
    let paths = recover trn Array[String] end
    for dir in dirs.values() do paths.push(_path(dir).path) end
    let modules = recover trn Array[ws.ModuleData] end
    for (dir, dependency) in dependencies.values() do
      modules.push(
        ws.ModuleData(
          dir,
          _path(dir),
          [_path(dependency)],
          ws.InProject,
          _path("").path,
          _path("").path))
    end
    let folders = ws.WorkspaceFolders(FileAuth(_h.env.root), consume paths)
    _manager.set_folders(folders, consume modules)

  fun ref change_settings() =>
    _manager.settings_changed()

  fun _path(dir: String): FilePath =>
    try _root.join(dir)? else _root end

  fun ref open(file: String) =>
    _manager.did_open(
      _uri(file), Notification(Methods.text_document().did_open(), None))

  fun ref save(file: String, text: String, send_text: Bool = true) =>
    write(file, text)
    let params =
      if send_text then JSONObject.update("text", text) else JSONObject end
    _manager.did_save(
      _uri(file), Notification(Methods.text_document().did_save(), params))

  fun ref close(file: String) =>
    _manager.did_close(
      _uri(file), Notification(Methods.text_document().did_close(), None))

  fun ref implementation(file: String, line: I64, col: (I64 | None) = 7) =>
    var pos = JSONObject.update("line", line)
    match col
    | let n: I64 => pos = pos.update("character", n)
    end
    let id = _requests.size().i64() + 1
    _requests(id) = "implementation"
    _manager.implementation(
      _uri(file),
      RequestMessage(
        id,
        "textDocument/implementation",
        JSONObject.update("position", pos)))

  fun ref tokens(file: String) =>
    let id = _requests.size().i64() + 1
    _requests(id) = "tokens"
    _manager.semantic_tokens(
      _uri(file),
      RequestMessage(id, Methods.text_document().semantic_tokens_full()))

  fun ref symbols(file: String) =>
    let id = _requests.size().i64() + 1
    _requests(id) = Path.dir(file)
    _manager.document_symbols(
      _uri(file),
      RequestMessage(id, Methods.text_document().document_symbol(), None))

  fun ref finish() =>
    match \exhaustive\ _held = None
    | (let package: FilePath,
      let result: (Program val | Array[Error val] val),
      let notify: CompilerNotify tag)
    =>
      _run = _run + 1
      notify.done_compiling(package, result, _run)
    | None =>
      _h.fail("no compilation to finish in step " + _step.string())
    end

  fun ref finish_all() =>
    """
    Finish this compilation, and each one that starts from now on.
    """
    _finish_all = true
    finish()

  fun _uri(file: String): String =>
    _ClientSpelling.uri(_root.path) + "/" + file

  fun _file(uri: String): String =>
    """
    Return the path in the workspace of a file, or the name of another file. The
    server encodes the URI of a file that isn't open differently on Windows.
    """
    for root in [_uri(""); Uris.from_path(_root.path) + "/"].values() do
      if uri.at(root) then return uri.substring(root.size().isize()) end
    end
    Path.base(uri)

  fun _package(dir: String): String =>
    try Path.rel(_root.path, dir)? else dir end

  fun ref _start_step() =>
    try
      _steps(_step)?.action(this)
      _barrier(5)
    else
      _h.complete(true)
    end

  fun ref _barrier(round_trips: I64) =>
    """
    Wait until the manager has handled what this actor sent to it, including the
    results of up to `round_trips` compilations in a row.
    """
    _manager.workspace_symbol(
      "",
      RequestMessage(-round_trips, Methods.workspace().symbol(), None))

  be send(msg: Message val) =>
    match msg
    | let response: ResponseMessage =>
      match response.id
      | let id: I64 if id < -1 => _barrier(-id - 1)
      | -1 =>
        try
          let expected = _steps(_step)?.expected
          let label: String = "step " + _step.string()
          _h.assert_array_eq_unordered[String](expected, _seen, label)
        end
        _seen.clear()
        _step = _step + 1
        _start_step()
      | let id: I64 if _requests.get_or_else(id, "") == "implementation" =>
        match response.err
        | let err: ResponseError =>
          _h.assert_eq[I64](ErrorCodes.invalid_params(), err.code)
          _seen.push("invalid position")
          return
        end
        if response.result is None then
          _seen.push("null")
          return
        end
        try
          let locations = JSONNav(response.result).as_array()?
          if locations.size() == 0 then _seen.push("empty") end
          for location in locations.values() do
            let item = JSONNav(location)
            let file = _file(item("uri").as_string()?)
            let line = item("range")("start")("line").as_i64()?
            _seen.push(file + ":" + line.string())
          end
        else
          _h.fail("Expected implementation locations")
        end
      | let id: I64 if _requests.get_or_else(id, "") == "tokens" =>
        let label: String = "tokens " + id.string() + " "
        _requests(id) = "answered"
        _h.assert_true(response.err is None)
        match response.result
        | None => _seen.push(label + "null")
        else
          try
            let data = JSONNav(response.result)("data").as_array()?
            _seen.push(label + data.print())
          else
            _h.fail("missing token data")
          end
        end
      | let id: I64 =>
        _seen.push(
          "symbols " + _requests.get_or_else(id, "?") + ":" +
          _symbol_names(response.result))
      end
    | let notification: Notification
      if notification.method == Methods.window().show_message()
    =>
      _seen.push("message")
    | let notification: Notification =>
      try
        let params = notification.params as JSONObject
        let uri = params("uri")? as String
        let file = _file(uri)
        let diagnostics = params("diagnostics")? as JSONArray
        let text: String = diagnostics.print()
        if text != _shown.get_or_else(file, "[]") then
          let count = diagnostics.size()
          _seen.push(
            if count == 0 then
              "no errors " + file
            elseif count == 1 then
              "errors " + file
            else
              count.string() + " errors " + file
            end)
        end
        _shown(file) = text
      else
        _h.fail("unexpected notification: " + notification.string())
      end
    end

  fun _symbol_names(result: (JSONValue | None)): String =>
    match result
    | let symbols': JSONArray =>
      let names = String
      for symbol in symbols'.values() do
        try
          let object' = symbol as JSONObject
          names.append(" ")
          names.append(object'("name")? as String)
          for child in (object'("children")? as JSONArray).values() do
            names.append(".")
            names.append((child as JSONObject)("name")? as String)
          end
        end
      end
      names.clone()
    else
      " none"
    end

  be compile(
    package: FilePath,
    paths: Array[FilePath] val,
    notify: CompilerNotify tag)
  =>
    _seen.push("compile " + _package(package.path))
    _h.assert_true(_held is None, "two compilations at once")
    let search_paths =
      recover val
        let all = [_DiagnosticErrors._stdlib()]
        for path in paths.values() do all.push(path.path) end
        all
      end
    let result =
      Compiler.compile(package, search_paths where limit = PassFinaliser)
    _held = (package, result, notify)
    if _finish_all then finish() end

  be log(data: String, message_type: MessageType = Debug) => None
  be apply_settings(settings: Settings) => None
  be set_notifier(notifier: Notifier tag) => None
  be dispose() => None

  be send_request(
    method: String,
    params: (JSONObject | JSONArray | None),
    notify: (ResponseNotify | None) = None)
  =>
    if method == "workspace/semanticTokens/refresh" then
      _seen.push("refresh")
    end

class \nodoc\ iso _ExpectedPackages is UnitTest
  fun name(): String => "compile_queue/expected"

  fun apply(h: TestHelper) =>
    let queue: ws.CompileQueue = ws.CompileQueue
    queue.opened(Path.join("first", "main.pony"))
    queue.opened(Path.join("second", "main.pony"))
    queue.start_next(FileAuth(h.env.root))
    queue.outdated("changed")
    queue.saved(Path.join("removed", "main.pony"), None)
    queue.remove("removed", ["failed"].values())

    let pending = ["first"; "second"; "changed"; "failed"]
    let batch = queue.expected()
    h.assert_eq[USize](pending.size(), batch.size())
    for dir in pending.values() do
      h.assert_true(queue.is_expected(dir), dir)
      h.assert_true(queue.is_expected(dir, batch), dir)
    end
    h.assert_false(queue.is_expected("removed"))
    h.assert_false(queue.is_expected("removed", batch))

    queue.finished()
    queue.failed("first", Array[String].values())
    for dir in pending.values() do
      queue.remove(dir, Array[String].values())
    end
    h.assert_eq[USize](0, queue.expected().size())
    for dir in pending.values() do
      h.assert_false(queue.is_expected(dir), dir)
    end
