use "pony_test"

primitive \nodoc\ _ParentOptionSpec
  """
  A command `get` whose parent has a required option and one that collects
  values.
  """
  fun apply(): CommandSpec ? =>
    CommandSpec.parent(
      "tool",
      "",
      [ OptionSpec.string("server", "" where short' = 's')?
        OptionSpec.string_seq("inc", "" where short' = 'I')?
      ],
      [CommandSpec.leaf("get", "", [], [ArgSpec.string("what", "")?])?])?
      .> add_help()?

class \nodoc\ iso _TestParentOption is UnitTest
  """
  The options of a parent command can be before or after the subcommand. A value
  from the environment only counts if the option isn't there.
  """
  fun name(): String => "cli/parent_option"

  fun apply(h: TestHelper) ? =>
    let spec = _ParentOptionSpec()?
    for (line, server, inc) in
      [ as (Array[String] val, String, String):
        (["tool"; "-s"; "a"; "get"; "x"], "a", "env")
        (["tool"; "get"; "-s"; "a"; "x"], "a", "env")
        (["tool"; "get"; "x"; "--server=a"], "a", "env")
        (["tool"; "-s"; "a"; "-I"; "1"; "get"; "x"], "a", "1")
        (["tool"; "-s"; "a"; "get"; "x"; "-I"; "1"], "a", "1")
        (["tool"; "-s"; "a"; "-I"; "1"; "get"; "-I"; "2"; "x"], "a", "1,2")
        (["tool"; "-s"; "a"; "get"; "-s"; "b"; "x"], "b", "env")
      ].values()
    do
      let case: String = " ".join(line.values())
      match \exhaustive\ CommandParser(spec).parse(line, ["TOOL_INC=env"])
      | let c: Command =>
        h.assert_eq[String]("tool/get", c.fullname(), case)
        h.assert_eq[String](server, c.option("server").string(), case)
        h.assert_eq[String](
          inc,
          ",".join(c.option("inc").string_seq().values()),
          case)
        h.assert_eq[String]("x", c.arg("what").string(), case)
      | let c: CommandHelp => h.fail(case + ": help")
      | let e: SyntaxError => h.fail(case + ": " + e.string())
      end
    end

class \nodoc\ iso _TestParentOptionLevels is UnitTest
  """
  The options of all commands above the last one are checked and get a value.
  """
  fun name(): String => "cli/parent_option/levels"

  fun apply(h: TestHelper) ? =>
    let spec =
      CommandSpec.parent(
        "tool",
        "",
        [ OptionSpec.string("server", "")?
          OptionSpec.i64("count", "" where default' = 3)?
          OptionSpec.string("level", "" where default' = "low")?
        ],
        [ CommandSpec.parent(
            "remote",
            "",
            [OptionSpec.bool("fast", "" where default' = true)?],
            [CommandSpec.leaf("get", "")?])?
        ])?

    match CommandParser(spec).parse(
      ["tool"; "remote"; "get"; "--server=a"],
      ["TOOL_LEVEL=high"])
    | let c: Command =>
      h.assert_eq[String]("a", c.option("server").string())
      h.assert_eq[I64](3, c.option("count").i64())
      h.assert_eq[String]("high", c.option("level").string())
      h.assert_true(c.option("fast").bool())
    else
      h.fail("the options aren't accepted")
    end

    match CommandParser(spec).parse(["tool"; "remote"; "get"])
    | let e: SyntaxError =>
      h.assert_eq[String](
        "Error: missing value for required option at: 'server'",
        e.string())
    else
      h.fail("the option isn't required")
    end

class \nodoc\ iso _TestParentOptionHelp is UnitTest
  """
  Help works if a required option of the parent command is missing.
  """
  fun name(): String => "cli/parent_option/help"

  fun apply(h: TestHelper) ? =>
    let spec = _ParentOptionSpec()?
    for (line, topic) in
      [ as (Array[String] val, String):
        (["tool"; "--help"], "tool")
        (["tool"; "help"], "tool")
        (["tool"; "help"; "get"], "tool get")
        (["tool"; "get"; "--help"], "tool get")
      ].values()
    do
      let case: String = " ".join(line.values())
      match \exhaustive\ CommandParser(spec).parse(line)
      | let c: Command => h.fail(case + ": command")
      | let c: CommandHelp => h.assert_eq[String](topic, c.fullname(), case)
      | let e: SyntaxError => h.fail(case + ": " + e.string())
      end
    end

class \nodoc\ iso _TestParentOptionMissing is UnitTest
  """
  A required option of the parent command has to be on the command line or in
  the environment.
  """
  fun name(): String => "cli/parent_option/missing"

  fun apply(h: TestHelper) ? =>
    let spec = _ParentOptionSpec()?
    match CommandParser(spec).parse(["tool"; "get"; "x"])
    | let e: SyntaxError =>
      h.assert_eq[String](
        "Error: missing value for required option at: 'server'",
        e.string())
    else
      h.fail("the option isn't required")
    end

    match CommandParser(spec).parse(["tool"; "get"; "x"], ["TOOL_SERVER=a"])
    | let c: Command =>
      h.assert_eq[String]("a", c.option("server").string())
    else
      h.fail("the environment isn't used")
    end
