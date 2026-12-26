use "pony_test"

actor \nodoc\ Main is TestList
  new create(env: Env) => PonyTest(env, this)
  new make() => None

  fun tag tests(test: PonyTest) =>
    // Tests below function across all systems and are listed alphabetically
    test(_TestBadArgName)
    test(_TestBadName)
    test(_TestBadOptionName)
    test(_TestBoolFormat)
    test(_TestBools)
    test(_TestChat)
    test(_TestDefaults)
    test(_TestDefaultWithSub)
    test(_TestDuplicate)
    test(_TestEnvs)
    test(_TestHelp)
    test(_TestHelpCommand)
    test(_TestHelpFalse)
    test(_TestHelpMultipleArgs)
    test(_TestHyphenArg)
    test(_TestIntegerFormat)
    test(_TestFloatFormat)
    test(_TestInvalidOptionFormat)
    test(_TestLongsEq)
    test(_TestLongsNext)
    test(_TestMinimal)
    test(_TestMinimalWithHelp)
    test(_TestMultipleEndOfOptions)
    test(_TestMustBeLeaf)
    test(_TestNegativeNumArg)
    test(_TestParentOption)
    test(_TestParentOptionHelp)
    test(_TestParentOptionLevels)
    test(_TestParentOptionMissing)
    test(_TestOptionStop)
    test(_TestShortsAdj)
    test(_TestShortsEq)
    test(_TestShortsNext)
    test(_TestUnexpectedArg)
    test(_TestUnknownCommand)
    test(_TestUnknownLong)
    test(_TestUnknownShort)

class \nodoc\ iso _TestMinimal is UnitTest
  fun name(): String => "cli/minimal"

  fun apply(h: TestHelper) ? =>
    let cs =
      CommandSpec.leaf(
        "minimal",
        "",
        [ OptionSpec.bool("aflag", "")?
        ])?

    h.assert_eq[String]("minimal", cs.name())
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())

    let args: Array[String] = ["ignored"; "--aflag=true"]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[String]("minimal", cmd.fullname())
    h.assert_eq[Bool](true, cmd.option("aflag").bool())

class \nodoc\ iso _TestMinimalWithHelp is UnitTest
  fun name(): String => "cli/minimal_help"

  fun apply(h: TestHelper) ? =>
    let cs = CommandSpec.leaf("minimal_help", "",[])? .> add_help()?
    h.assert_eq[String]("minimal_help", cs.name())
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())

    let args: Array[String] = ["--help"]
    // test for successful parsing
    let cmd_err = CommandParser(cs).parse(args) as Command

class \nodoc\ iso _TestBadArgName is UnitTest
  fun name(): String => "cli/bad_arg_name"

  fun apply(h: TestHelper) ? =>
    for bad_name in ["an arg"; ""; "-x"; "1abc"; "_a"].values() do
      try
        let a = ArgSpec.string(bad_name)?
        h.fail("expected error on bad arg name: " + a.name())
      end
    end
    for good_name in ["a"; "A"; "a1"; "a-b"; "a_b"; "aB1-_"].values() do
      let a = ArgSpec.string(good_name)?
      h.assert_eq[String](good_name, a.name())
    end

class \nodoc\ iso _TestBadName is UnitTest
  fun name(): String => "cli/badname"

  fun apply(h: TestHelper) ? =>
    for bad_name in ["min imal"; ""; "-x"; "1abc"; "_a"].values() do
      try
        let cs = CommandSpec.leaf(bad_name, "")?
        h.fail("expected error on bad command name: " + cs.name())
      end
    end
    for good_name in ["a"; "A"; "a1"; "a-b"; "a_b"; "aB1-_"].values() do
      let cs = CommandSpec.leaf(good_name, "")?
      h.assert_eq[String](good_name, cs.name())
    end

class \nodoc\ iso _TestBadOptionName is UnitTest
  fun name(): String => "cli/bad_option_name"

  fun apply(h: TestHelper) ? =>
    for bad_name in ["an opt"; ""; "-x"; "1abc"; "_a"].values() do
      try
        let o = OptionSpec.bool(bad_name)?
        h.fail("expected error on bad option name: " + o.name())
      end
    end
    for good_name in ["a"; "A"; "a1"; "a-b"; "a_b"; "aB1-_"].values() do
      let o = OptionSpec.bool(good_name)?
      h.assert_eq[String](good_name, o.name())
    end

class \nodoc\ iso _TestUnknownCommand is UnitTest
  fun name(): String => "cli/unknown_command"

  // Negative test: unknown command should report
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.chat_cli_spec()?
    h.assert_false(cs.is_leaf())
    h.assert_true(cs.is_parent())

    let args: Array[String] =
      [ "ignored"
      "unknown"
    ]

    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    match cmd_err
    | let se: SyntaxError => None
      h.assert_eq[String]("Error: unknown command at: 'unknown'", se.string())
    else
      h.fail("expected syntax error for unknown command: " + cmd_err.string())
    end

class \nodoc\ iso _TestUnexpectedArg is UnitTest
  fun name(): String => "cli/unexpected_arg"

  // Negative test: unexpected arg/command token should report
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.bools_cli_spec()?
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())

    let args: Array[String] =
      [ "ignored"
      "unknown"
    ]

    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    match cmd_err
    | let se: SyntaxError => None
      h.assert_eq[String](
        "Error: too many positional arguments at: 'unknown'", se.string())
    else
      h.fail("expected syntax error for unknown command: " + cmd_err.string())
    end

class \nodoc\ iso _TestUnknownShort is UnitTest
  fun name(): String => "cli/unknown_short"

  // Negative test: unknown short option should report
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.bools_cli_spec()?
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())

    let args: Array[String] =
      [ "ignored"
      "-Z"
    ]

    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    match cmd_err
    | let se: SyntaxError => None
      h.assert_eq[String]("Error: unknown short option at: 'Z'", se.string())
    else
      h.fail(
        "expected syntax error for unknown short option: " + cmd_err.string())
    end

class \nodoc\ iso _TestUnknownLong is UnitTest
  fun name(): String => "cli/unknown_long"

  // Negative test: unknown long option should report
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.bools_cli_spec()?
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())

    let args: Array[String] =
      [ "ignored"
      "--unknown"
    ]

    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    match cmd_err
    | let se: SyntaxError => None
      h.assert_eq[String](
        "Error: unknown long option at: 'unknown'", se.string())
    else
      h.fail(
        "expected syntax error for unknown long option: " + cmd_err.string())
    end

class \nodoc\ iso _TestHyphenArg is UnitTest
  fun name(): String => "cli/hyphen"

  // Rule 1
  fun apply(h: TestHelper) ? =>
    let cs =
      CommandSpec.leaf(
        "minimal" where args' =
        [ ArgSpec.string("name", "")?
        ])?
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())
    let args: Array[String] = ["ignored"; "-"]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[String]("minimal", cmd.fullname())
    h.assert_eq[String]("-", cmd.arg("name").string())

class \nodoc\ iso _TestIntegerFormat is UnitTest
  fun name(): String => "cli/integer_format"

  fun apply(h: TestHelper) ? =>
    // Separate specs so each test targets exactly one conversion.
    // All options and args have defaults so a missing value is never
    // the error source.
    let i64_opt_spec =
      CommandSpec.leaf(
        "app",
        "",
        [OptionSpec.i64("intr", "" where short' = 'I', default' = 0)?])?
    let u64_opt_spec =
      CommandSpec.leaf(
        "app",
        "",
        [OptionSpec.u64("uintr", "" where short' = 'U', default' = 0)?])?
    let i64_arg_spec =
      CommandSpec.leaf(
        "app",
        "",
        Array[OptionSpec](),
        [ArgSpec.i64("n", "" where default' = 0)?])?
    let u64_arg_spec =
      CommandSpec.leaf(
        "app",
        "",
        Array[OptionSpec](),
        [ArgSpec.u64("u", "" where default' = 0)?])?

    // Inputs outside the documented grammar. Each must produce a SyntaxError.
    let bad_inputs: Array[String] =
      [ "0x10"; "0X10"; "0xff"; "0b101"; "0B101"
        "1_000"; "_1"; "1_"; "1__0"; "0x_10"
      ]

    for input in bad_inputs.values() do
      match CommandParser(i64_opt_spec).parse(["app"; "--intr=" + input])
      | let se: SyntaxError => None
      else
        h.fail("I64 option should reject: " + input)
      end

      match CommandParser(u64_opt_spec).parse(["app"; "--uintr=" + input])
      | let se: SyntaxError => None
      else
        h.fail("U64 option should reject: " + input)
      end

      match CommandParser(i64_arg_spec).parse(["app"; input])
      | let se: SyntaxError => None
      else
        h.fail("I64 positional arg should reject: " + input)
      end

      match CommandParser(u64_arg_spec).parse(["app"; input])
      | let se: SyntaxError => None
      else
        h.fail("U64 positional arg should reject: " + input)
      end
    end

    // Negative non-decimal inputs
    let signed_bad: Array[String] = ["-0x10"; "-0b11"; "-_5"]
    for input in signed_bad.values() do
      match CommandParser(i64_opt_spec).parse(["app"; "--intr=" + input])
      | let se: SyntaxError => None
      else
        h.fail("I64 option should reject: " + input)
      end

      match CommandParser(i64_arg_spec).parse(["app"; input])
      | let se: SyntaxError => None
      else
        h.fail("I64 positional arg should reject: " + input)
      end
    end

    // U64 rejects negative values
    match CommandParser(u64_opt_spec).parse(["app"; "--uintr=-5"])
    | let se: SyntaxError => None
    else
      h.fail("U64 option should reject: -5")
    end

    match CommandParser(u64_arg_spec).parse(["app"; "-5"])
    | let se: SyntaxError => None
    else
      h.fail("U64 positional arg should reject: -5")
    end

    // Valid decimal inputs must still work
    let cmd1 =
      CommandParser(i64_opt_spec).parse(["app"; "-I=42"]) as Command
    h.assert_eq[I64](42, cmd1.option("intr").i64())

    let cmd2 =
      CommandParser(u64_opt_spec).parse(["app"; "-U=47"]) as Command
    h.assert_eq[U64](47, cmd2.option("uintr").u64())

    let cmd3 =
      CommandParser(i64_arg_spec).parse(["app"; "5"]) as Command
    h.assert_eq[I64](5, cmd3.arg("n").i64())

    let cmd4 =
      CommandParser(u64_arg_spec).parse(["app"; "10"]) as Command
    h.assert_eq[U64](10, cmd4.arg("u").u64())

    // Negative I64 still works
    let cmd5 =
      CommandParser(i64_opt_spec).parse(["app"; "-I=-5"]) as Command
    h.assert_eq[I64](-5, cmd5.option("intr").i64())

    let cmd6 =
      CommandParser(i64_arg_spec).parse(["app"; "-5"]) as Command
    h.assert_eq[I64](-5, cmd6.arg("n").i64())

    // Zero is valid for both
    let cmd7 =
      CommandParser(i64_opt_spec).parse(["app"; "-I=0"]) as Command
    h.assert_eq[I64](0, cmd7.option("intr").i64())

    let cmd8 =
      CommandParser(u64_opt_spec).parse(["app"; "-U=0"]) as Command
    h.assert_eq[U64](0, cmd8.option("uintr").u64())

    // Leading zeros are decimal, not octal
    let cmd9 =
      CommandParser(i64_opt_spec).parse(["app"; "-I=007"]) as Command
    h.assert_eq[I64](7, cmd9.option("intr").i64())

    let cmd10 =
      CommandParser(u64_opt_spec).parse(["app"; "-U=007"]) as Command
    h.assert_eq[U64](7, cmd10.option("uintr").u64())

    // Env vars with bad input should also be rejected
    let env_spec =
      CommandSpec.leaf(
        "app",
        "",
        [ OptionSpec.i64("intr", "" where short' = 'I', default' = 0)?
          OptionSpec.u64("uintr", "" where short' = 'U', default' = 0)?
        ])?

    match CommandParser(env_spec).parse(["app"], ["APP_INTR=0x10"])
    | let se: SyntaxError => None
    else
      h.fail("I64 env var should reject hex")
    end

    match CommandParser(env_spec).parse(["app"], ["APP_UINTR=1_000"])
    | let se: SyntaxError => None
    else
      h.fail("U64 env var should reject underscores")
    end

class \nodoc\ iso _TestBoolFormat is UnitTest
  fun name(): String => "cli/bool_format"

  fun apply(h: TestHelper) ? =>
    let bool_opt_spec =
      CommandSpec.leaf(
        "app",
        "",
        [OptionSpec.bool("flag", "" where short' = 'f', default' = false)?])?
    let bool_arg_spec =
      CommandSpec.leaf(
        "app",
        "",
        Array[OptionSpec](),
        [ArgSpec.bool("b", "" where default' = false)?])?

    let bad_inputs: Array[String] =
      ["TRUE"; "FALSE"; "True"; "False"; "tRuE"; "fAlSe"; "YES"; "NO"; "1"; "0"]

    for input in bad_inputs.values() do
      match CommandParser(bool_opt_spec).parse(["app"; "--flag=" + input])
      | let se: SyntaxError => None
      else
        h.fail("Bool option should reject: " + input)
      end

      match CommandParser(bool_arg_spec).parse(["app"; input])
      | let se: SyntaxError => None
      else
        h.fail("Bool positional arg should reject: " + input)
      end
    end

    // Valid lowercase inputs
    let cmd1 =
      CommandParser(bool_opt_spec).parse(["app"; "--flag=true"]) as Command
    h.assert_eq[Bool](true, cmd1.option("flag").bool())

    let cmd2 =
      CommandParser(bool_opt_spec).parse(["app"; "--flag=false"]) as Command
    h.assert_eq[Bool](false, cmd2.option("flag").bool())

    let cmd3 =
      CommandParser(bool_arg_spec).parse(["app"; "true"]) as Command
    h.assert_eq[Bool](true, cmd3.arg("b").bool())

    let cmd4 =
      CommandParser(bool_arg_spec).parse(["app"; "false"]) as Command
    h.assert_eq[Bool](false, cmd4.arg("b").bool())

    // Bool option without explicit value defaults to true
    let cmd5 =
      CommandParser(bool_opt_spec).parse(["app"; "--flag"]) as Command
    h.assert_eq[Bool](true, cmd5.option("flag").bool())

    // Env var with bad input
    let env_spec =
      CommandSpec.leaf(
        "app",
        "",
        [OptionSpec.bool("flag", "" where short' = 'f', default' = false)?])?

    match CommandParser(env_spec).parse(["app"], ["APP_FLAG=TRUE"])
    | let se: SyntaxError => None
    else
      h.fail("Bool env var should reject uppercase TRUE")
    end

    match CommandParser(env_spec).parse(["app"], ["APP_FLAG=True"])
    | let se: SyntaxError => None
    else
      h.fail("Bool env var should reject mixed-case True")
    end

class \nodoc\ iso _TestFloatFormat is UnitTest
  fun name(): String => "cli/float_format"

  fun apply(h: TestHelper) ? =>
    let f64_opt_spec =
      CommandSpec.leaf(
        "app",
        "",
        [OptionSpec.f64("fl", "" where short' = 'F', default' = 0.0)?])?
    let f64_arg_spec =
      CommandSpec.leaf(
        "app",
        "",
        Array[OptionSpec](),
        [ArgSpec.f64("f", "" where default' = 0.0)?])?

    let bad_inputs: Array[String] =
      [ "Inf"; "-Inf"; "inf"; "-inf"; "infinity"; "-infinity"
        "NaN"; "nan"
        "1e5"; "1E5"; "1.5e-3"; "1.5E-3"
        "0x1.0p10"; "0x10"
        "  42"; "42 "; " 42.0"
        "+5"; "+5.0"
        ".5"; "-.5"; "5."; "-5."
        ""; "-"; "."
        "abc"; "1.2.3"
      ]

    for input in bad_inputs.values() do
      match CommandParser(f64_opt_spec).parse(["app"; "--fl=" + input])
      | let se: SyntaxError => None
      else
        h.fail("F64 option should reject: " + input)
      end

      match CommandParser(f64_arg_spec).parse(["app"; input])
      | let se: SyntaxError => None
      else
        h.fail("F64 positional arg should reject: " + input)
      end
    end

    // Valid decimal inputs
    let cmd1 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=42.0"]) as Command
    h.assert_eq[F64](42.0, cmd1.option("fl").f64())

    let cmd2 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=3"]) as Command
    h.assert_eq[F64](3.0, cmd2.option("fl").f64())

    let cmd3 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=-5.25"]) as Command
    h.assert_eq[F64](-5.25, cmd3.option("fl").f64())

    let cmd4 =
      CommandParser(f64_arg_spec).parse(["app"; "1.5"]) as Command
    h.assert_eq[F64](1.5, cmd4.arg("f").f64())

    let cmd5 =
      CommandParser(f64_arg_spec).parse(["app"; "-1.5"]) as Command
    h.assert_eq[F64](-1.5, cmd5.arg("f").f64())

    let cmd6 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=0"]) as Command
    h.assert_eq[F64](0.0, cmd6.option("fl").f64())

    let cmd7 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=0.0"]) as Command
    h.assert_eq[F64](0.0, cmd7.option("fl").f64())

    let cmd8 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=007"]) as Command
    h.assert_eq[F64](7.0, cmd8.option("fl").f64())

    let cmd9 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=-5"]) as Command
    h.assert_eq[F64](-5.0, cmd9.option("fl").f64())

    let cmd10 =
      CommandParser(f64_opt_spec).parse(
        ["app"; "-F=12345678.123456789"]) as Command
    h.assert_eq[F64](12345678.123456789, cmd10.option("fl").f64())

    let cmd11 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=-0"]) as Command
    h.assert_eq[F64](0.0, cmd11.option("fl").f64())

    let cmd12 =
      CommandParser(f64_opt_spec).parse(["app"; "-F=-0.0"]) as Command
    h.assert_eq[F64](0.0, cmd12.option("fl").f64())

    // Env var with bad input
    let env_spec =
      CommandSpec.leaf(
        "app",
        "",
        [OptionSpec.f64("fl", "" where short' = 'F', default' = 0.0)?])?

    match CommandParser(env_spec).parse(["app"], ["APP_FL=1e5"])
    | let se: SyntaxError => None
    else
      h.fail("F64 env var should reject scientific notation")
    end

    match CommandParser(env_spec).parse(["app"], ["APP_FL=Inf"])
    | let se: SyntaxError => None
    else
      h.fail("F64 env var should reject Inf")
    end

class \nodoc\ iso _TestInvalidOptionFormat is UnitTest
  fun name(): String => "cli/invalid_option_format"

  fun apply(h: TestHelper) ? =>
    let cs =
      CommandSpec.leaf(
        "app",
        "",
        [ OptionSpec.bool("aa", "" where short' = 'a', default' = false)?
        ],
        [ ArgSpec.string("rest", "" where default' = "none")?
          ArgSpec.i64("num", "" where default' = 0)?
        ])?

    // Tokens that look like malformed options should be rejected
    for bad in ["-=x"; "-="; "-!"; "-@"].values() do
      match CommandParser(cs).parse(["app"; bad])
      | let se: SyntaxError =>
        h.assert_true(
          se.string().contains("unrecognized option format"),
          bad + " should give 'unrecognized option format' but got: " +
            se.string())
      else
        h.fail(bad + " should be a SyntaxError")
      end
    end

    // Negative numbers as positional args must still work
    let cmd1 = CommandParser(cs).parse(["app"; "-5"; "-3"]) as Command
    h.assert_eq[String]("-5", cmd1.arg("rest").string())
    h.assert_eq[I64](-3, cmd1.arg("num").i64())

    // Bare hyphen as a positional arg must still work
    let cmd2 = CommandParser(cs).parse(["app"; "-"]) as Command
    h.assert_eq[String]("-", cmd2.arg("rest").string())

    // After --, malformed tokens are positional args, not errors
    let cmd3 = CommandParser(cs).parse(["app"; "--"; "-=x"]) as Command
    h.assert_eq[String]("-=x", cmd3.arg("rest").string())

class \nodoc\ iso _TestBools is UnitTest
  fun name(): String => "cli/bools"

  // Rules 2, 3, 5, 7 w/ Bools
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.bools_cli_spec()?
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())

    let args: Array[String] = ["ignored"; "-ab"; "-c=true"; "-d=false"]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[String]("bools", cmd.fullname())
    h.assert_eq[Bool](true, cmd.option("aaa").bool())
    h.assert_eq[Bool](true, cmd.option("bbb").bool())
    h.assert_eq[Bool](true, cmd.option("ccc").bool())
    h.assert_eq[Bool](false, cmd.option("ddd").bool())

class \nodoc\ iso _TestDefaults is UnitTest
  fun name(): String => "cli/defaults"

  // Rules 2, 3, 5, 6
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())

    let args: Array[String] =
      ["ignored"; "-B"; "-S--"; "-I42"; "-U47"; "-F42.0"]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[Bool](true, cmd.option("boolo").bool())
    h.assert_eq[String]("astring", cmd.option("stringo").string())
    h.assert_eq[I64](42, cmd.option("into").i64())
    h.assert_eq[U64](47, cmd.option("uinto").u64())
    h.assert_eq[F64](42.0, cmd.option("floato").f64())
    h.assert_eq[USize](0, cmd.option("stringso").string_seq().size())

class \nodoc\ iso _TestDefaultWithSub is UnitTest
  fun name(): String => "cli/default_with_sub"

  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.default_with_sub_spec()?
    h.assert_true(cs.is_parent())

    let cmd = CommandParser(cs).parse([ "cmd"; "sub" ]) as Command

    h.assert_eq[String]("foo", cmd.option("arg").string())

class \nodoc\ iso _TestShortsAdj is UnitTest
  fun name(): String => "cli/shorts_adjacent"

  // Rules 2, 3, 5, 6, 8
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?
    h.assert_true(cs.is_leaf())
    h.assert_false(cs.is_parent())

    let args: Array[String] =
      [ "ignored"
      "-BS--"; "-I42"; "-U47"; "-F42.0"; "-zaaa"; "-zbbb"
    ]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[Bool](true, cmd.option("boolr").bool())
    h.assert_eq[String]("--", cmd.option("stringr").string())
    h.assert_eq[I64](42, cmd.option("intr").i64())
    h.assert_eq[U64](47, cmd.option("uintr").u64())
    h.assert_eq[F64](42.0, cmd.option("floatr").f64())
    let stringso = cmd.option("stringso")
    h.assert_eq[USize](2, stringso.string_seq().size())
    h.assert_eq[String]("aaa", stringso.string_seq()(0)?)
    h.assert_eq[String]("bbb", stringso.string_seq()(1)?)

    let ambiguous_args: Array[String] =
      [ "ignored"; "-swords=with=signs"
      ]
    let cmd_syntax = CommandParser(cs).parse(ambiguous_args)
    match \exhaustive\ cmd_syntax
    | let se: SyntaxError =>
      h.assert_eq[String](
        "Error: ambiguous args for short option at: 's'", se.string())
    else
      h.fail("expected syntax error for ambiguous args: " + cmd_syntax.string())
    end

class \nodoc\ iso _TestShortsEq is UnitTest
  fun name(): String => "cli/shorts_eq"

  // Rules 2, 3, 5, 7
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?

    let args: Array[String] =
      [ "ignored"
      "-BS=astring"; "-s=words=with=signs"
      "-I=42"; "-U=47"; "-F=42.0"; "-z=aaa"; "-z=bbb"
    ]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[Bool](true, cmd.option("boolr").bool())
    h.assert_eq[String]("astring", cmd.option("stringr").string())
    h.assert_eq[String]("words=with=signs", cmd.option("stringo").string())
    h.assert_eq[I64](42, cmd.option("intr").i64())
    h.assert_eq[U64](47, cmd.option("uintr").u64())
    h.assert_eq[F64](42.0, cmd.option("floatr").f64())
    let stringso = cmd.option("stringso")
    h.assert_eq[USize](2, stringso.string_seq().size())
    h.assert_eq[String]("aaa", stringso.string_seq()(0)?)
    h.assert_eq[String]("bbb", stringso.string_seq()(1)?)

class \nodoc\ iso _TestShortsNext is UnitTest
  fun name(): String => "cli/shorts_next"

  // Rules 2, 3, 5, 8
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?

    let args: Array[String] =
      [ "ignored"
      "-BS"; "--"; "-s"; "words=with=signs"
      "-I"; "42"; "-U"; "47"
      "-F"; "42.0"; "-z"; "aaa"; "-z"; "bbb"
    ]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[Bool](true, cmd.option("boolr").bool())
    h.assert_eq[String]("--", cmd.option("stringr").string())
    h.assert_eq[String]("words=with=signs", cmd.option("stringo").string())
    h.assert_eq[I64](42, cmd.option("intr").i64())
    h.assert_eq[U64](47, cmd.option("uintr").u64())
    h.assert_eq[F64](42.0, cmd.option("floatr").f64())
    let stringso = cmd.option("stringso")
    h.assert_eq[USize](2, stringso.string_seq().size())
    h.assert_eq[String]("aaa", stringso.string_seq()(0)?)
    h.assert_eq[String]("bbb", stringso.string_seq()(1)?)

class \nodoc\ iso _TestLongsEq is UnitTest
  fun name(): String => "cli/longs_eq"

  // Rules 4, 5, 7
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?

    let args: Array[String] =
      [ "ignored"
      "--boolr=true"; "--stringr=astring"; "--stringo=words=with=signs"
      "--intr=42"; "--uintr=47"; "--floatr=42.0"
      "--stringso=aaa"; "--stringso=bbb"
    ]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[Bool](true, cmd.option("boolr").bool())
    h.assert_eq[String]("astring", cmd.option("stringr").string())
    h.assert_eq[String]("words=with=signs", cmd.option("stringo").string())
    h.assert_eq[I64](42, cmd.option("intr").i64())
    h.assert_eq[U64](47, cmd.option("uintr").u64())
    h.assert_eq[F64](42.0, cmd.option("floatr").f64())
    let stringso = cmd.option("stringso")
    h.assert_eq[USize](2, stringso.string_seq().size())
    h.assert_eq[String]("aaa", stringso.string_seq()(0)?)
    h.assert_eq[String]("bbb", stringso.string_seq()(1)?)

class \nodoc\ iso _TestLongsNext is UnitTest
  fun name(): String => "cli/longs_next"

  // Rules 4, 5, 8
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?

    let args: Array[String] =
      [ "ignored"
      "--boolr"; "--stringr"; "--"; "--stringo"; "words=with=signs"
      "--intr"; "42"; "--uintr"; "47"; "--floatr"; "42.0"
      "--stringso"; "aaa"; "--stringso"; "bbb"
    ]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[String]("--", cmd.option("stringr").string())
    h.assert_eq[String]("words=with=signs", cmd.option("stringo").string())
    h.assert_eq[I64](42, cmd.option("intr").i64())
    h.assert_eq[U64](47, cmd.option("uintr").u64())
    h.assert_eq[F64](42.0, cmd.option("floatr").f64())
    let stringso = cmd.option("stringso")
    h.assert_eq[USize](2, stringso.string_seq().size())
    h.assert_eq[String]("aaa", stringso.string_seq()(0)?)
    h.assert_eq[String]("bbb", stringso.string_seq()(1)?)

class \nodoc\ iso _TestEnvs is UnitTest
  fun name(): String => "cli/envs"

  // Rules
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?

    let args: Array[String] =
      [ "ignored"
    ]
    let envs: Array[String] =
      [ "SIMPLE_BOOLR=true"
      "SIMPLE_STRINGR=astring"
      "SIMPLE_INTR=42"
      "SIMPLE_UINTR=47"
      "SIMPLE_FLOATR=42.0"
    ]
    let cmd_err = CommandParser(cs).parse(args, envs)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[Bool](true, cmd.option("boolr").bool())
    h.assert_eq[String]("astring", cmd.option("stringr").string())
    h.assert_eq[I64](42, cmd.option("intr").i64())
    h.assert_eq[U64](47, cmd.option("uintr").u64())
    h.assert_eq[F64](42.0, cmd.option("floatr").f64())

class \nodoc\ iso _TestNegativeNumArg is UnitTest
  fun name(): String => "cli/negative_num_arg"

  fun apply(h: TestHelper) ? =>
    let cs =
      CommandSpec.leaf(
        "app",
        "",
        [ OptionSpec.bool("aa", "" where short' = 'a', default' = false)?
          OptionSpec.i64("num", "" where short' = 'n', default' = 0)?
        ],
        [ ArgSpec.i64("n", "" where default' = 0)?
          ArgSpec.f64("f", "" where default' = 0.0)?
        ])?

    // Negative integer positional arg
    let cmd1 = CommandParser(cs).parse(["app"; "-5"; "1.0"]) as Command
    h.assert_eq[I64](-5, cmd1.arg("n").i64())
    h.assert_eq[F64](1.0, cmd1.arg("f").f64())

    // Negative float positional arg
    let cmd2 = CommandParser(cs).parse(["app"; "5"; "-1.5"]) as Command
    h.assert_eq[I64](5, cmd2.arg("n").i64())
    h.assert_eq[F64](-1.5, cmd2.arg("f").f64())

    // Negative values via -- still work
    let cmd3 = CommandParser(cs).parse(["app"; "--"; "-5"; "-1.5"]) as Command
    h.assert_eq[I64](-5, cmd3.arg("n").i64())
    h.assert_eq[F64](-1.5, cmd3.arg("f").f64())

    // Short options still work
    let cmd4 = CommandParser(cs).parse(["app"; "-a"; "-5"; "1.0"]) as Command
    h.assert_eq[Bool](true, cmd4.option("aa").bool())
    h.assert_eq[I64](-5, cmd4.arg("n").i64())

    // Negative value as option arg still works
    let cmd5 =
      CommandParser(cs).parse(["app"; "-n"; "-5"; "0"; "1.0"]) as Command
    h.assert_eq[I64](-5, cmd5.option("num").i64())
    h.assert_eq[I64](0, cmd5.arg("n").i64())

class \nodoc\ iso _TestOptionStop is UnitTest
  fun name(): String => "cli/option_stop"

  // Rules 2, 3, 5, 7, 9
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?

    let args: Array[String] =
      [ "ignored"
      "-BS=astring"; "-I=42"; "-F=42.0"; "-U=23"
      "--"; "-f=1.0"
    ]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[String]("-f=1.0", cmd.arg("words").string())
    h.assert_eq[F64](42.0, cmd.option("floato").f64())

class \nodoc\ iso _TestDuplicate is UnitTest
  fun name(): String => "cli/duplicate"

  // Rules 4, 5, 7, 10
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?

    let args: Array[String] =
      [ "ignored"
      "--boolr=true"; "--stringr=astring"; "--intr=42"; "--uintr=47"
      "--floatr=42.0"; "--stringr=newstring"
    ]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[String]("newstring", cmd.option("stringr").string())

class \nodoc\ iso _TestChat is UnitTest
  fun name(): String => "cli/chat"

  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.chat_cli_spec()?
    h.assert_false(cs.is_leaf())
    h.assert_true(cs.is_parent())

    let args: Array[String] =
      [ "ignored"
      "--admin"; "--name=carl"; "say"; "-v80"; "hi"; "yo"; "hey"
    ]

    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command

    h.assert_eq[String]("chat/say", cmd.fullname())

    h.assert_eq[String]("say", cmd.spec().name())

    let f1 = cmd.option("admin")
    h.assert_eq[String]("admin", f1.spec().name())
    h.assert_eq[Bool](true, f1.bool())

    let f2 = cmd.option("name")
    h.assert_eq[String]("name", f2.spec().name())
    h.assert_eq[String]("carl", f2.string())

    let f3 = cmd.option("volume")
    h.assert_eq[String]("volume", f3.spec().name())
    h.assert_eq[F64](80.0, f3.f64())

    let a1 = cmd.arg("words")
    h.assert_eq[String]("words", a1.spec().name())
    let words = a1.string_seq()
    h.assert_eq[USize](3, words.size())
    h.assert_eq[String]("hi", words(0)?)
    h.assert_eq[String]("yo", words(1)?)
    h.assert_eq[String]("hey", words(2)?)

class \nodoc\ iso _TestMustBeLeaf is UnitTest
  fun name(): String => "cli/must_be_leaf"

  // Negative test: can't just supply parent command
  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.chat_cli_spec()?
    h.assert_false(cs.is_leaf())
    h.assert_true(cs.is_parent())

    let args: Array[String] =
      [ "ignored"
      "--admin"; "--name=carl"; "config"
    ]

    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    match cmd_err
    | let se: SyntaxError => None
    else
      h.fail("expected syntax error for non-leaf command: " + cmd_err.string())
    end

class \nodoc\ iso _TestHelp is UnitTest
  fun name(): String => "cli/help"

  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.chat_cli_spec()?

    let ch_err = Help.for_command(cs, ["config"; "server"])
    let ch = ch_err as CommandHelp

    let help = ch.help_string()
    h.log(help)
    h.assert_true(help.contains("Address of the server"))

class \nodoc\ iso _TestHelpCommand is UnitTest
  fun name(): String => "cli/help-command"

  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.chat_cli_spec()?

    // "help" with no args yields general help
    match CommandParser(cs).parse(["ignored"; "--name=test"; "help"])
    | let ch: CommandHelp =>
      h.assert_true(ch.help_string().contains("chat"))
    else
      h.fail("expected CommandHelp for 'help' with no args")
    end

    // "help config" yields help for the config command
    match CommandParser(cs).parse(["ignored"; "--name=test"; "help"; "config"])
    | let ch: CommandHelp =>
      h.assert_true(ch.help_string().contains("Configuration commands"))
    else
      h.fail("expected CommandHelp for 'help config'")
    end

    // "help config server" yields help for the config server command
    match CommandParser(cs).parse(
      ["ignored"; "--name=test"; "help"; "config"; "server"])
    | let ch: CommandHelp =>
      h.assert_true(ch.help_string().contains("Address of the server"))
    else
      h.fail("expected CommandHelp for 'help config server'")
    end

    // "help nonexistent" yields a SyntaxError
    match CommandParser(cs).parse(
      ["ignored"; "--name=test"; "help"; "nonexistent"])
    | let se: SyntaxError => None
    else
      h.fail("expected SyntaxError for 'help nonexistent'")
    end

    // "--help" flag on a nested subcommand yields help for that command
    match CommandParser(cs).parse(
      ["ignored"; "--name=test"; "config"; "server"; "--help"])
    | let ch: CommandHelp =>
      h.assert_true(ch.help_string().contains("Address of the server"))
    else
      h.fail("expected CommandHelp for 'config server --help'")
    end

class \nodoc\ iso _TestHelpFalse is UnitTest
  fun name(): String => "cli/help-false"

  fun apply(h: TestHelper) ? =>
    let cs =
      CommandSpec.leaf(
        "bools",
        "A sample CLI with four bool options",
        [ OptionSpec.string("name" where short' = 'n', default' = "John")?
        ])? .> add_help()?
    let args =
      [ "ignored"
        "--help=false"
      ]
    let cmd = CommandParser(cs).parse(args)
    match \exhaustive\ cmd
    | let c: Command =>
      h.assert_false(c.option("help").bool())
      h.assert_eq[String]("John", c.option("name").string())
    | let ch: CommandHelp =>
      h.fail("--help=false is interpretet as demanding help output.")
    | let se: SyntaxError =>
      h.fail("--help=false is not handled correctly: " + se.string())
    end

class \nodoc\ iso _TestHelpMultipleArgs is UnitTest
  fun name(): String => "cli/help-multiple-args"

  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.simple_cli_spec()?

    let help = cs.help_string()
    h.log(help)
    h.assert_true(
      help.contains("simple <words> <argz>"))

class \nodoc\ iso _TestMultipleEndOfOptions is UnitTest
  fun name(): String => "cli/multiple-end-of-options"

  fun apply(h: TestHelper) ? =>
    let cs = _Fixtures.corral_spec()?

    let args: Array[String] =
      ["ignored"; "exec"; "--"; "lldb"; "ponyc"; "--"; "-v"]
    let cmd_err = CommandParser(cs).parse(args)
    h.log("Parsed: " + cmd_err.string())

    let cmd = cmd_err as Command
    h.assert_eq[String]("corral/exec", cmd.fullname())

    let argss = cmd.arg("args").string_seq()
    h.assert_eq[String]("lldb", argss(0)?)
    h.assert_eq[String]("ponyc", argss(1)?)
    h.assert_eq[String]("--", argss(2)?)
    h.assert_eq[String]("-v", argss(3)?)

primitive _Fixtures
  fun bools_cli_spec(): CommandSpec box ? =>
    """
    Builds and returns the spec for a CLI with four bool options.
    """
    CommandSpec.leaf(
      "bools",
      "A sample CLI with four bool options",
      [ OptionSpec.bool("aaa" where short' = 'a')?
        OptionSpec.bool("bbb" where short' = 'b')?
        OptionSpec.bool("ccc" where short' = 'c')?
        OptionSpec.bool("ddd" where short' = 'd')?
      ])?

  fun simple_cli_spec(): CommandSpec box ? =>
    """
    Builds and returns the spec for a CLI with short options of each type.
    """
    CommandSpec.leaf(
      "simple",
      "A sample program with various short options, optional and required",
      [ OptionSpec.bool("boolr" where short' = 'B')?
        OptionSpec.bool("boolo" where short' = 'b', default' = true)?
        OptionSpec.string("stringr" where short' = 'S')?
        OptionSpec.string("stringo" where short' = 's', default' = "astring")?
        OptionSpec.i64("intr" where short' = 'I')?
        OptionSpec.i64("into" where short' = 'i', default' = I64(42))?
        OptionSpec.u64("uintr" where short' = 'U')?
        OptionSpec.u64("uinto" where short' = 'u', default' = U64(47))?
        OptionSpec.f64("floatr" where short' = 'F')?
        OptionSpec.f64("floato" where short' = 'f', default' = F64(42.0))?
        OptionSpec.string_seq("stringso" where short' = 'z')?
      ],
      [ ArgSpec.string("words" where default' = "hello")?
        ArgSpec.string_seq("argz")?
      ])?

  fun chat_cli_spec(): CommandSpec box ? =>
    """
    Builds and returns the spec for a sample chat client's CLI.
    """
    CommandSpec.parent(
      "chat",
      "A sample chat program",
      [ OptionSpec.bool("admin", "Chat as admin" where default' = false)?
        OptionSpec.string("name", "Your name" where short' = 'n')?
        OptionSpec.f64(
          "volume",
          "Chat volume" where short' = 'v',
          default' = 1.0)?
      ],
      [ CommandSpec.leaf(
          "say",
          "Say something",
          Array[OptionSpec](),
          [ ArgSpec.string_seq("words", "The words to say")?
          ])?
        CommandSpec.leaf(
          "emote",
          "Send an emotion",
          [ OptionSpec.f64(
              "speed",
              "Emote play speed" where default' = F64(1.0))?
          ],
          [ ArgSpec.string("emotion", "Emote to send")?
          ])?
        CommandSpec.parent(
          "config",
          "Configuration commands",
          Array[OptionSpec](),
          [ CommandSpec.leaf(
              "server",
              "Server configuration",
              Array[OptionSpec](),
              [ ArgSpec.string("address", "Address of the server")?
              ])?
          ])?
      ])? .> add_help()?

  fun corral_spec(): CommandSpec box ? =>
    """
    A snippet from Corral's command spec to demonstrate multiple end of
    option arguments
    """
    CommandSpec.parent(
      "corral",
      "",
      [ OptionSpec.u64(
          "debug",
          "Configure debug output: 0=off, 1=err, 2=warn, 3=info, 4=fine."
          where short' = 'g',
          default' = 0)?
      ],
      [ CommandSpec.leaf(
          "exec",
          "For executing shell commands which require user interaction",
          Array[OptionSpec](),
          [ ArgSpec.string_seq("args", "Arguments to run.")?
          ])?
      ])?

  fun default_with_sub_spec(): CommandSpec box ? =>
    let root =
      CommandSpec.parent(
        "cmd",
        "Main command",
        [ OptionSpec.string("arg", "an arg" where default' = "foo")? ])?
    let sub = CommandSpec.leaf("sub", "Sub command")?

    root.add_command(sub)?
    root.add_help()?
    root
