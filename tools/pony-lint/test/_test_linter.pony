use "pony_test"
use "collections"
use "files"
use lint = ".."

primitive \nodoc\ _NoASTRules
  """Empty AST rules array for text-only linter tests."""
  fun apply(): Array[lint.ASTRule val] val =>
    recover val Array[lint.ASTRule val] end

primitive \nodoc\ _NoTextRules
  """Empty text rules array for AST-only linter tests."""
  fun apply(): Array[lint.TextRule val] val =>
    recover val Array[lint.TextRule val] end

primitive \nodoc\ _LineLengthRules
  """LineLength as the sole AST rule."""
  fun apply(): Array[lint.ASTRule val] val =>
    recover val [as lint.ASTRule val: lint.LineLength] end

primitive \nodoc\ _LineLengthOnlyConfig
  """Config that disables everything except style/line-length."""
  fun apply(): lint.LintConfig =>
    let rules =
      recover val
        let m = Map[String, lint.RuleStatus]
        m("style") = lint.RuleOff
        m("style/line-length") = lint.RuleOn
        m
      end
    lint.LintConfig(recover val Set[String] end, rules)

primitive \nodoc\ _WriteLongPony
  """Write a valid Pony file with a comment line exceeding 80 columns."""
  fun apply(file: File ref, long_line: String val) =>
    file.print("actor Main")
    file.print("  new create(env: Env) =>")
    file.print("    // " + long_line)
    file.print("    None")

primitive \nodoc\ _PonyPath
  """Extract PONYPATH from environment and split into module paths."""
  fun apply(
    vars: (Array[String val] val | None))
    : Array[String val] val
  =>
    match vars
    | let env_vars: Array[String val] val =>
      for pair in env_vars.values() do
        if pair.at("PONYPATH=") then
          let pp: String val = pair.substring(ISize(9))
          return recover val
            let result = Array[String val]
            for p in Path.split_list(pp).values() do
              result.push(p)
            end
            result
          end
        end
      end
    end
    recover val Array[String val] end

class \nodoc\ _TestLinterSingleFile is UnitTest
  """Linting a single file with a violation produces diagnostics."""
  fun name(): String => "Linter: single file with violation"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      let pony_file =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "test.pony"))
      let file = File(pony_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      _WriteLongPony(file, long_line)
      file.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths)
      let targets = recover val [as String val: tmp.path] end
      (let diags, let exit_code) = linter.run(targets)
      h.assert_true(diags.size() > 0)
      match exit_code
      | lint.ExitViolations => h.assert_true(true)
      else
        h.fail("expected ExitViolations")
      end

      // Cleanup
      pony_file.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterCleanFile is UnitTest
  """Linting a clean file produces no diagnostics."""
  fun name(): String => "Linter: clean file -> no diagnostics"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      let pony_file =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "test.pony"))
      let file = File(pony_file)
      file.print("actor Main")
      file.print("  new create(env: Env) =>")
      file.print("    None")
      file.dispose()

      let text_rules: Array[lint.TextRule val] val =
        recover val
          Array[lint.TextRule val]
            .> push(lint.TrailingWhitespace)
            .> push(lint.HardTabs)
            .> push(lint.CommentSpacing)
        end
      let registry =
        lint.RuleRegistry(
          text_rules,
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths)
      let targets = recover val [as String val: tmp.path] end
      (let diags, let exit_code) = linter.run(targets)
      h.assert_eq[USize](0, diags.size())
      match exit_code
      | lint.ExitSuccess => h.assert_true(true)
      else
        h.fail("expected ExitSuccess")
      end

      pony_file.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterSkipsCorral is UnitTest
  """Files in _corral/ are not discovered."""
  fun name(): String => "Linter: skips _corral directory"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      // Create _corral subdirectory with a .pony file
      let corral_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "_corral"))
      corral_dir.mkdir()
      let corral_file =
        FilePath(
          FileAuth(auth), Path.join(corral_dir.path, "dep.pony"))
      let file = File(corral_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      _WriteLongPony(file, long_line)
      file.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths)
      let targets = recover val [as String val: tmp.path] end
      (let diags, _) = linter.run(targets)
      h.assert_eq[USize](0, diags.size())

      corral_file.remove()
      corral_dir.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterSuppressedDiagnosticsFiltered is UnitTest
  """Suppressed diagnostics are filtered out."""
  fun name(): String => "Linter: suppressed diagnostics filtered"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      let pony_file =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "test.pony"))
      let file = File(pony_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      let content: String val =
        recover val
          String
            .> append("actor Main\n")
            .> append("  new create(env: Env) =>\n")
            .> append("    // pony-lint: allow style/line-length\n")
            .> append("    // " + long_line + "\n")
            .> append("    None\n")
        end
      file.write(content)
      file.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths)
      let targets = recover val [as String val: tmp.path] end
      (let diags, _) = linter.run(targets)
      h.assert_eq[USize](0, diags.size())

      pony_file.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterDiagnosticsSorted is UnitTest
  """Diagnostics from multiple files are sorted."""
  fun name(): String => "Linter: diagnostics sorted across files"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      // Create two files with violations — sorted order by filename.
      // Prefix `  // ` is 5 chars so the space in long_line must
      // land at col 80 to keep both words on their side.
      let long_line =
        recover val
          String .> append("a".mul(74)) .> append(" ") .> append("a".mul(25))
        end

      let file_b =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "b.pony"))
      let fb = File(file_b)
      fb.print("primitive B")
      fb.print("  // " + long_line)
      fb.dispose()

      let file_a =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "a.pony"))
      let fa = File(file_a)
      fa.print("primitive A")
      fa.print("  // " + long_line)
      fa.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths)
      let targets = recover val [as String val: tmp.path] end
      (let diags, _) = linter.run(targets)
      h.assert_eq[USize](2, diags.size())
      // Verify sorted by file
      try
        h.assert_true(diags(0)?.file < diags(1)?.file)
      else
        h.fail("could not access diagnostics")
      end

      file_a.remove()
      file_b.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterNonExistentTarget is UnitTest
  """Non-existent target produces lint/io-error and ExitError."""
  fun name(): String => "Linter: non-existent target"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    let registry =
      lint.RuleRegistry(
        _NoTextRules(),
        _LineLengthRules(),
        lint.LintConfig.default())
    let cwd = Path.cwd()
    let pkg_paths = _PonyPath(h.env.vars)
    let linter =
      lint.Linter(
        registry, FileAuth(auth), cwd, pkg_paths)
    let targets =
      recover val [as String val: "no_such_file_or_dir_xyzzy"] end
    (let diags, let exit_code) = linter.run(targets)
    h.assert_true(diags.size() > 0)
    try
      h.assert_eq[String]("lint/io-error", diags(0)?.rule_id)
      h.assert_true(diags(0)?.message.contains("not found"))
    else
      h.fail("could not access diagnostic")
    end
    match exit_code
    | lint.ExitError => h.assert_true(true)
    else
      h.fail("expected ExitError")
    end

class \nodoc\ _TestLinterRespectsGitignore is UnitTest
  """Files matching .gitignore patterns are excluded from linting."""
  fun name(): String => "Linter: respects .gitignore"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      // Create .git dir to simulate a git repo
      let git_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, ".git"))
      git_dir.mkdir()
      // Create .gitignore that ignores the "generated" directory
      let gitignore =
        File(
          FilePath(
            FileAuth(auth), Path.join(tmp.path, ".gitignore")))
      gitignore.print("generated/")
      gitignore.dispose()
      // Create a "generated" directory with a .pony file containing a
      // violation
      let gen_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "generated"))
      gen_dir.mkdir()
      let gen_file =
        FilePath(
          FileAuth(auth), Path.join(gen_dir.path, "gen.pony"))
      let gf = File(gen_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      _WriteLongPony(gf, long_line)
      gf.dispose()
      // Create a non-ignored .pony file that is clean
      let clean_file =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "clean.pony"))
      let cf = File(clean_file)
      cf.print("actor Main")
      cf.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths)
      let targets = recover val [as String val: tmp.path] end
      (let diags, let exit_code) = linter.run(targets)
      // The generated/ file should be ignored, only clean.pony is linted
      h.assert_eq[USize](0, diags.size())
      match exit_code
      | lint.ExitSuccess => h.assert_true(true)
      else
        h.fail("expected ExitSuccess")
      end

      // Cleanup
      gen_file.remove()
      gen_dir.remove()
      clean_file.remove()
      FilePath(
        FileAuth(auth), Path.join(tmp.path, ".gitignore")).remove()
      git_dir.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterExplicitFileBypassesIgnore is UnitTest
  """Explicit file targets are linted even when matching .gitignore."""
  fun name(): String =>
    "Linter: explicit file target bypasses .gitignore"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      // Create .git dir to simulate a git repo
      let git_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, ".git"))
      git_dir.mkdir()
      // Create .gitignore that ignores *.pony
      let gitignore =
        File(
          FilePath(
            FileAuth(auth), Path.join(tmp.path, ".gitignore")))
      gitignore.print("*.pony")
      gitignore.dispose()
      // Create a .pony file with a violation
      let pony_file =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "test.pony"))
      let f = File(pony_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      _WriteLongPony(f, long_line)
      f.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths)
      // Target the file directly, not the directory
      let targets =
        recover val
          [as String val: Path.join(tmp.path, "test.pony")]
        end
      (let diags, _) = linter.run(targets)
      // File should be linted despite matching .gitignore
      h.assert_true(diags.size() > 0)

      // Cleanup
      pony_file.remove()
      FilePath(
        FileAuth(auth), Path.join(tmp.path, ".gitignore")).remove()
      git_dir.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterRespectsGitignoreFromParent is UnitTest
  """Parent .gitignore applies when the target is a subdirectory."""
  fun name(): String =>
    "Linter: parent .gitignore applies to subdirectory target"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      // Create .git dir at root
      let git_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, ".git"))
      git_dir.mkdir()
      // .gitignore at root ignores "generated/" directory
      let gitignore =
        File(
          FilePath(
            FileAuth(auth), Path.join(tmp.path, ".gitignore")))
      gitignore.print("generated/")
      gitignore.dispose()
      // Create src/ subdirectory as the lint target
      let src_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "src"))
      src_dir.mkdir()
      // Create generated/ under src/ with a violation
      let gen_dir =
        FilePath(
          FileAuth(auth), Path.join(src_dir.path, "generated"))
      gen_dir.mkdir()
      let gen_file =
        FilePath(
          FileAuth(auth), Path.join(gen_dir.path, "gen.pony"))
      let gf = File(gen_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      _WriteLongPony(gf, long_line)
      gf.dispose()
      // Create a clean file in src/
      let clean_file =
        FilePath(
          FileAuth(auth), Path.join(src_dir.path, "clean.pony"))
      let cf = File(clean_file)
      cf.print("actor Main")
      cf.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths)
      let targets = recover val [as String val: src_dir.path] end
      (let diags, let exit_code) = linter.run(targets)
      // generated/ should be ignored via parent .gitignore
      h.assert_eq[USize](0, diags.size())
      match exit_code
      | lint.ExitSuccess => h.assert_true(true)
      else
        h.fail("expected ExitSuccess")
      end

      // Cleanup
      gen_file.remove()
      gen_dir.remove()
      clean_file.remove()
      src_dir.remove()
      FilePath(
        FileAuth(auth), Path.join(tmp.path, ".gitignore")).remove()
      git_dir.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterSubdirConfigDisablesRule is UnitTest
  """Subdirectory .pony-lint.json disables a rule for that subtree."""
  fun name(): String =>
    "Linter: subdir config disables rule"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end

      // Root file with a long line (violation)
      let root_file =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "root.pony"))
      let rf = File(root_file)
      _WriteLongPony(rf, long_line)
      rf.dispose()

      // Create examples/ subdirectory
      let examples_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "examples"))
      examples_dir.mkdir()

      // examples/.pony-lint.json disables line-length
      let config_file =
        File(
          FilePath(
            FileAuth(auth),
            Path.join(examples_dir.path, ".pony-lint.json")))
      config_file.print(
        """{"rules": {"style/line-length": "off"}}""")
      config_file.dispose()

      // examples/ file with a long line (should NOT be flagged)
      let ex_file =
        FilePath(
          FileAuth(auth), Path.join(examples_dir.path, "ex.pony"))
      let ef = File(ex_file)
      _WriteLongPony(ef, long_line)
      ef.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths
          where root_dir = tmp.path)
      let targets = recover val [as String val: tmp.path] end
      (let diags, _) = linter.run(targets)

      // Only root.pony should have a violation
      h.assert_eq[USize](1, diags.size())
      try
        h.assert_true(diags(0)?.file.contains("root.pony"))
      else
        h.fail("could not access diagnostic")
      end

      // Cleanup
      ex_file.remove()
      FilePath(
        FileAuth(auth),
        Path.join(examples_dir.path, ".pony-lint.json")).remove()
      examples_dir.remove()
      root_file.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterSubdirConfigEnablesRule is UnitTest
  """Subdirectory config enables a rule disabled by root config."""
  fun name(): String =>
    "Linter: subdir config enables rule"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end

      // Root .pony-lint.json disables line-length
      let root_config =
        File(
          FilePath(
            FileAuth(auth),
            Path.join(tmp.path, ".pony-lint.json")))
      root_config.print(
        """{"rules": {"style/line-length": "off"}}""")
      root_config.dispose()

      // Root file with a long line (should NOT be flagged)
      let root_file =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "root.pony"))
      let rf = File(root_file)
      _WriteLongPony(rf, long_line)
      rf.dispose()

      // Create strict/ subdirectory
      let strict_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "strict"))
      strict_dir.mkdir()

      // strict/.pony-lint.json re-enables line-length
      let strict_config =
        File(
          FilePath(
            FileAuth(auth),
            Path.join(strict_dir.path, ".pony-lint.json")))
      strict_config.print(
        """{"rules": {"style/line-length": "on"}}""")
      strict_config.dispose()

      // strict/ file with a long line (SHOULD be flagged)
      let strict_file =
        FilePath(
          FileAuth(auth), Path.join(strict_dir.path, "strict.pony"))
      let sf = File(strict_file)
      _WriteLongPony(sf, long_line)
      sf.dispose()

      let file_auth = FileAuth(auth)
      let root_rules =
        recover val
          let m = Map[String, lint.RuleStatus]
          m("style") = lint.RuleOff
          m("style/line-length") = lint.RuleOff
          m
        end
      let config =
        lint.LintConfig(recover val Set[String] end, root_rules)
      let registry =
        lint.RuleRegistry(
          _NoTextRules(), _LineLengthRules(), config)
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, file_auth, tmp.path, pkg_paths
          where root_dir = tmp.path)
      let targets = recover val [as String val: tmp.path] end
      (let diags, _) = linter.run(targets)

      // Only strict.pony should have a violation
      h.assert_eq[USize](1, diags.size())
      try
        h.assert_true(diags(0)?.file.contains("strict.pony"))
      else
        h.fail("could not access diagnostic")
      end

      // Cleanup
      strict_file.remove()
      FilePath(
        FileAuth(auth),
        Path.join(strict_dir.path, ".pony-lint.json")).remove()
      strict_dir.remove()
      root_file.remove()
      FilePath(
        FileAuth(auth),
        Path.join(tmp.path, ".pony-lint.json")).remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterSubdirConfigError is UnitTest
  """Malformed subdirectory config produces lint/config-error diagnostic."""
  fun name(): String =>
    "Linter: subdir config error"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?

      // Create sub/ directory with malformed config
      let sub_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "sub"))
      sub_dir.mkdir()

      let bad_config =
        File(
          FilePath(
            FileAuth(auth),
            Path.join(sub_dir.path, ".pony-lint.json")))
      bad_config.print("{not valid json}")
      bad_config.dispose()

      // A clean file in sub/
      let sub_file =
        FilePath(
          FileAuth(auth), Path.join(sub_dir.path, "test.pony"))
      let sf = File(sub_file)
      sf.print("actor Main")
      sf.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths
          where root_dir = tmp.path)
      let targets = recover val [as String val: tmp.path] end
      (let diags, let exit_code) = linter.run(targets)

      // Should have a config-error diagnostic
      var found_config_error = false
      for d in diags.values() do
        if d.rule_id == "lint/config-error" then
          found_config_error = true
          h.assert_true(d.message.contains("malformed JSON"))
        end
      end
      h.assert_true(found_config_error)
      match exit_code
      | lint.ExitError => h.assert_true(true)
      else
        h.fail("expected ExitError")
      end

      // Cleanup
      sub_file.remove()
      FilePath(
        FileAuth(auth),
        Path.join(sub_dir.path, ".pony-lint.json")).remove()
      sub_dir.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterSubdirConfigCategoryCleaning is UnitTest
  """Child category off overrides parent rule-specific on."""
  fun name(): String =>
    "Linter: subdir config category cleaning"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?

      // Root config enables line-length explicitly
      let root_rules =
        recover val
          let m = Map[String, lint.RuleStatus]
          m("style/line-length") = lint.RuleOn
          m
        end
      let config =
        lint.LintConfig(recover val Set[String] end, root_rules)

      // Create examples/ with category-off config
      let examples_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "examples"))
      examples_dir.mkdir()

      let ex_config =
        File(
          FilePath(
            FileAuth(auth),
            Path.join(examples_dir.path, ".pony-lint.json")))
      ex_config.print("""{"rules": {"style": "off"}}""")
      ex_config.dispose()

      // Long line in examples/ (should NOT be flagged)
      let ex_file =
        FilePath(
          FileAuth(auth), Path.join(examples_dir.path, "ex.pony"))
      let ef = File(ex_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      _WriteLongPony(ef, long_line)
      ef.dispose()

      let registry =
        lint.RuleRegistry(_NoTextRules(), _LineLengthRules(), config)
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths
          where root_dir = tmp.path)
      let targets =
        recover val [as String val: examples_dir.path] end
      (let diags, _) = linter.run(targets)

      // No violations — category cleaning removed rule-specific "on"
      h.assert_eq[USize](0, diags.size())

      // Cleanup
      ex_file.remove()
      FilePath(
        FileAuth(auth),
        Path.join(examples_dir.path, ".pony-lint.json")).remove()
      examples_dir.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterExplicitFileSubdirConfig is UnitTest
  """Explicit file target respects config in its directory."""
  fun name(): String =>
    "Linter: explicit file target uses subdir config"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?

      // Create examples/ with config disabling line-length
      let examples_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "examples"))
      examples_dir.mkdir()

      let ex_config =
        File(
          FilePath(
            FileAuth(auth),
            Path.join(examples_dir.path, ".pony-lint.json")))
      ex_config.print(
        """{"rules": {"style/line-length": "off"}}""")
      ex_config.dispose()

      // Long line in examples/ — should NOT be flagged
      let ex_file =
        FilePath(
          FileAuth(auth), Path.join(examples_dir.path, "ex.pony"))
      let ef = File(ex_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      _WriteLongPony(ef, long_line)
      ef.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths
          where root_dir = tmp.path)
      // Target the file directly, not the directory
      let targets =
        recover val
          [ as String val:
            Path.join(examples_dir.path, "ex.pony")
          ]
        end
      (let diags, _) = linter.run(targets)

      // No violations — subdir config disables line-length
      h.assert_eq[USize](0, diags.size())

      // Cleanup
      ex_file.remove()
      FilePath(
        FileAuth(auth),
        Path.join(examples_dir.path, ".pony-lint.json")).remove()
      examples_dir.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

class \nodoc\ _TestLinterIntermediateConfigLoading is UnitTest
  """Intermediate config between root and target is loaded."""
  fun name(): String =>
    "Linter: intermediate config loading"

  fun apply(h: TestHelper) =>
    let auth = h.env.root
    try
      let tmp = FilePath.mkdtemp(FileAuth(auth), "pony-lint-test")?

      // Create mid/ with config disabling line-length
      let mid_dir =
        FilePath(
          FileAuth(auth), Path.join(tmp.path, "mid"))
      mid_dir.mkdir()

      let mid_config =
        File(
          FilePath(
            FileAuth(auth),
            Path.join(mid_dir.path, ".pony-lint.json")))
      mid_config.print(
        """{"rules": {"style/line-length": "off"}}""")
      mid_config.dispose()

      // Create mid/sub/ as the lint target
      let sub_dir =
        FilePath(
          FileAuth(auth), Path.join(mid_dir.path, "sub"))
      sub_dir.mkdir()

      // Long line in sub/ — should NOT be flagged (inherits mid/ config)
      let sub_file =
        FilePath(
          FileAuth(auth), Path.join(sub_dir.path, "test.pony"))
      let sf = File(sub_file)
      let long_line =
        recover val
          String .> append("a".mul(72)) .> append(" ") .> append("a".mul(27))
        end
      _WriteLongPony(sf, long_line)
      sf.dispose()

      let registry =
        lint.RuleRegistry(
          _NoTextRules(),
          _LineLengthRules(),
          _LineLengthOnlyConfig())
      let pkg_paths = _PonyPath(h.env.vars)
      // Target is sub/, so mid/ is an intermediate directory
      let linter =
        lint.Linter(
          registry, FileAuth(auth), tmp.path, pkg_paths
          where root_dir = tmp.path)
      let targets = recover val [as String val: sub_dir.path] end
      (let diags, _) = linter.run(targets)

      // No violations — mid/ config disables line-length
      h.assert_eq[USize](0, diags.size())

      // Cleanup
      sub_file.remove()
      sub_dir.remove()
      FilePath(
        FileAuth(auth),
        Path.join(mid_dir.path, ".pony-lint.json")).remove()
      mid_dir.remove()
      tmp.remove()
    else
      h.fail("could not create temp directory")
    end

primitive \nodoc\ _LintTree
  """
  Write Pony files, in directories one level below a new directory or in that
  directory, and lint the directory. Return each diagnostic as its rule and the
  name of its file, sorted. Optionally include the line and column.
  """
  fun apply(
    h: TestHelper,
    files: Array[(String, String, String)] val,
    rules: Array[lint.ASTRule val] val,
    statuses: Array[(String, lint.RuleStatus)] val,
    include_location: Bool = false)
    : (Array[String] val, lint.ExitCode) ?
  =>
    let auth = FileAuth(h.env.root)
    let tmp = FilePath.mkdtemp(auth, "pony-lint-test")?

    for (dir, name, source) in files.values() do
      let dir_path = FilePath(auth, Path.join(tmp.path, dir))
      dir_path.mkdir()
      File(FilePath(auth, Path.join(dir_path.path, name)))
        .> write(source)
        .> dispose()
    end

    let config_rules =
      recover val
        let m = Map[String, lint.RuleStatus]
        for (id, status) in statuses.values() do m(id) = status end
        m
      end
    let config =
      lint.LintConfig(recover val Set[String] end, config_rules)
    let registry = lint.RuleRegistry(_NoTextRules(), rules, config)
    let linter =
      lint.Linter(
        registry,
        auth,
        tmp.path,
        _PonyPath(h.env.vars)
        where root_dir = tmp.path)
    (let diags, let exit_code) =
      linter.run(recover val [as String val: tmp.path] end)
    tmp.remove()

    let found = recover iso Array[String] end
    for d in diags.values() do
      let entry: String val = d.rule_id + " " + Path.base(d.file)
      if include_location then
        found.push(entry + ":" + d.line.string() + ":" + d.column.string())
      else
        found.push(entry)
      end
    end
    (consume found, exit_code)

class \nodoc\ _TestLinterSubdirsParseRules is UnitTest
  """
  Rules that need only the syntax run on each subdirectory of a target,
  whether or not the parent uses it, and at each depth.
  """
  fun name(): String =>
    "Linter: parse-level rules run on subdirectories"

  fun apply(h: TestHelper) ? =>
    let long: String val =
      "  // " + recover val String .> append("a b ".mul(25)) end + "\n"
    let files: Array[(String, String, String)] val =
      recover val
        [ (".", "top.pony", "use \"used\"\n\nprimitive Top\n" + long)
          ("used", "used.pony", "primitive Used\n" + long)
          ("unused", "unused.pony", "primitive Unused\n" + long)
          ("used/deep", "deep.pony", "primitive Deep\n" + long) ]
      end
    (let found, let exit_code) =
      _LintTree(
        h,
        files,
        _LineLengthRules(),
        recover val
          [ ("style", lint.RuleOff)
            ("style/line-length", lint.RuleOn) ]
        end)?

    h.assert_array_eq_unordered[String](
      [ "style/line-length top.pony"
        "style/line-length used.pony"
        "style/line-length unused.pony"
        "style/line-length deep.pony" ],
      found)
    h.assert_is[lint.ExitCode](lint.ExitViolations, exit_code)

class \nodoc\ _TestLinterSubdirsExprRules is UnitTest
  """
  Rules that need type checking run on a subdirectory when only the
  subdirectory has code for them. `child` and its parent use each other.
  """
  fun name(): String =>
    "Linter: expr-level rules run on subdirectories"

  fun apply(h: TestHelper) ? =>
    let parent =
      """
      use "child"

      primitive Red
      primitive Blue
      type Color is (Red | Blue)

      class Parent
        let child: Child = Child
      """
    let match_color =
      """
        fun name(c: Color): String =>
          match c
          | Red => "red"
          | Blue => "blue"
          end
      """
    let child: String val = "use \"..\"\n\nclass Child\n" + match_color
    let unused: String val = "use \"..\"\n\nclass Unused\n" + match_color
    let files: Array[(String, String, String)] val =
      recover val
        [ (".", "parent.pony", parent)
          ("child", "child.pony", child)
          ("unused", "unused.pony", unused) ]
      end
    (let found, let exit_code) =
      _LintTree(
        h,
        files,
        recover val [as lint.ASTRule val: lint.ExhaustiveMatch] end,
        recover val
          [ ("style", lint.RuleOff)
            ("safety/exhaustive-match", lint.RuleOn) ]
        end)?

    h.assert_array_eq_unordered[String](
      [ "safety/exhaustive-match child.pony"
        "safety/exhaustive-match unused.pony" ],
      found)
    h.assert_is[lint.ExitCode](lint.ExitViolations, exit_code)

class \nodoc\ _TestLinterFieldDiagnostics is UnitTest
  fun name(): String =>
    "Linter: constructors do not duplicate field initializer diagnostics"

  fun apply(h: TestHelper) ? =>
    let source =
      """
      class Sample
        let ok: Bool = true
        let result: U8 = match ok
          | true => 1
          | false => 2
          end
        let second: U8 = match ok
          | true => 3
          | false => 4
          end
        new create() => None
        new other() => None
      """
    (let found, let exit_code) =
      _LintTree(
        h,
        [ (".", "sample.pony", source) ],
        [as lint.ASTRule val: lint.ExhaustiveMatch],
        [ ("style", lint.RuleOff); ("safety/exhaustive-match", lint.RuleOn) ]
        where include_location = true)?

    h.assert_is[lint.ExitCode](lint.ExitViolations, exit_code)
    h.assert_array_eq_unordered[String](
      [ "safety/exhaustive-match sample.pony:3:20"
        "safety/exhaustive-match sample.pony:7:20" ],
      found)
