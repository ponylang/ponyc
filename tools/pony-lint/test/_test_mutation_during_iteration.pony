use "pony_test"
use ast = "pony_compiler"
use lint = ".."

class \nodoc\ _TestMutationDuringIteration is UnitTest
  fun name(): String => "MutationDuringIteration: report each mutating call"
  fun exclusion_group(): String => "ast-compile"

  fun apply(h: TestHelper) ? =>
    let source =
      """
      use "collections"

      class Sample
        let items: Array[U8] = []

        fun ref maps(m: Map[U8, U8], other: Map[U8, U8]) =>
          for (k, v) in m.pairs() do
            m(k) = v
            m.insert(k, v)
            m.insert_if_absent(k, v)
            m.upsert(k, v, {(a, b) => a + b })
            m.concat(other.pairs())
            m.compact()
            try m.remove(k)? end
            m.clear()
            other.clear()
            m.contains(k)
          else
            m.clear()
          end
          m.clear()

        fun ref sets(s: Set[U8]) =>
          let also = s
          for x in also.values() do
            s.unset(x)
            also.set(x)
          end

        fun ref arrays(other: Sample, m: Map[U8, U8]) =>
          let alias' = items
          let it = alias'.values()
          for (x, k) in (it, m.keys()) do
            this.items.push(x)
            other.items.push(x)
            m(k) = x
            items.>push(1).>push(2)
            items.push_u8(1)
            try items(0)? = 2 end
            let inside = items
            inside.clear()
          end
          let unused = items.values()
          while items.size() > 0 do items.clear() end
          for i in items.keys() do
            try items.shift()? end
          end

      class Lookalike
        fun values(): Iterator[U8] => [as U8: 0].values()
        fun ref clear() => None

        fun ref run() =>
          for i in values() do clear() end
      """
    (let program, let sf) =
      _ASTTestHelper.compile(h, source where pass = ast.PassExpr)?
    let file = (program.module() as ast.Module).file() as ast.SourceFile
    let diags = _CollectRuleDiags(file, sf, lint.MutationDuringIteration)
    let actual = Array[String]
    for d in diags.values() do
      h.assert_eq[String]("safety/mutation-during-iteration", d.rule_id)
      h.assert_eq[String](sf.rel_path, d.file)
      actual.push(d.line.string() + ":" + d.column.string())
    end
    h.assert_array_eq_unordered[String](
      [ "8:12"; "9:9"; "10:9"; "11:9"; "12:9"; "13:9"; "14:13"; "15:9"
        "26:9"; "27:12"
        "34:18"; "36:12"; "37:14"; "37:23"; "38:13"; "39:21"; "41:14"
        "46:17" ],
      actual)

class \nodoc\ _TestMutationDuringIterationConfig is UnitTest
  fun name(): String => "MutationDuringIteration: opt in and suppress a call"
  fun exclusion_group(): String => "ast-compile"

  fun apply(h: TestHelper) ? =>
    let source =
      """
      primitive Example
        fun apply(a: Array[U8]) =>
          for item in a.values() do
            // pony-lint: allow safety/mutation-during-iteration
            a.push(item)
          end
      """
    let other =
      """
      primitive Unsuppressed
        fun apply(a: Array[U8]) =>
          for item in a.values() do a.clear() end
      """
    let files: Array[(String, String, String)] val =
      [ (".", "example.pony", source); (".", "other.pony", other) ]
    let rules: Array[lint.ASTRule val] val =
      [as lint.ASTRule val: lint.MutationDuringIteration]
    (let off, let clean) =
      _LintTree(h, files, rules, [ ("style", lint.RuleOff) ])?
    h.assert_eq[USize](0, off.size())
    h.assert_is[lint.ExitCode](lint.ExitSuccess, clean)
    (let on, let result) =
      _LintTree(
        h,
        files,
        rules,
        [ ("style", lint.RuleOff)
          ("safety/mutation-during-iteration", lint.RuleOn) ])?
    h.assert_array_eq[String](
      ["safety/mutation-during-iteration other.pony"], on)
    h.assert_is[lint.ExitCode](lint.ExitViolations, result)

class \nodoc\ _TestMutationDuringIterationReceivers is UnitTest
  fun name(): String => "MutationDuringIteration: receivers and union order"
  fun exclusion_group(): String => "ast-compile"

  fun apply(h: TestHelper) ? =>
    let source =
      """
      use "collections"

      class Example
        embed items: Array[U8] = Array[U8]
        var more: Array[U8] = []

        fun ref run() =>
          let m = Map[U8, U8]
          let other = Map[U8, U8]
          var xs = Array[U8]
          for k in m.keys() do
            other.clear()
            try m.remove(k)? end
          end
          for x in xs.values() do xs.push(x) end
          for x in items.values() do items.clear() end
          for x in more.values() do more.clear() end

        fun a(xs: (List[U8] | Array[U8])) =>
          for x in xs.values() do xs.clear() end

        fun b(xs: (Array[U8] | List[U8])) =>
          for x in xs.values() do xs.clear() end

        fun moved(xs: Array[U8]) =>
          let it = xs.values()
          for x in consume it do xs.clear() end
          let alias' = xs
          for x in (consume alias').values() do xs.clear() end
      """
    (let program, let sf) =
      _ASTTestHelper.compile(h, source where pass = ast.PassExpr)?
    let file = (program.module() as ast.Module).file() as ast.SourceFile
    let diags = _CollectRuleDiags(file, sf, lint.MutationDuringIteration)
    let actual = Array[USize]
    for d in diags.values() do actual.push(d.line) end
    h.assert_array_eq_unordered[USize](
      [13; 15; 16; 17; 20; 23; 27; 29], actual)

class \nodoc\ _TestMutationDuringIterationCopies is UnitTest
  fun name(): String => "MutationDuringIteration: one report per source call"
  fun exclusion_group(): String => "ast-compile"

  fun apply(h: TestHelper) ? =>
    let source =
      """
      class Example
        let items: Array[U8] = [as U8: 1]
        let done: None =
          (for x in items.values() do items.clear() end; None)
        let ok: Bool = true
        let result: U8 = match ok
          | true => 1
          | false => 2
          end

        new create() => None
        new other() => None
      """
    let loops =
      """
      primitive Nested
        fun apply(a: Array[U8], b: Array[U8]) =>
          for x in a.values() do
            for y in b.values() do
              a.clear()
              b.clear()
            end
            for z in a.values() do a.clear() end
          end
      """
    let local =
      """
      class HashMap
        fun values(): Iterator[U8] => [as U8: 1].values()
        fun ref clear() => None
        fun ref run() =>
          for x in values() do clear() end
      """
    (let found, let result) =
      _LintTree(
        h,
        [ (".", "fields.pony", source)
          (".", "nested.pony", loops)
          ("collections", "local.pony", local) ],
        [ as lint.ASTRule val:
          lint.MutationDuringIteration
          lint.ExhaustiveMatch ],
        [ ("style", lint.RuleOff); ("safety", lint.RuleOn) ])?
    h.assert_is[lint.ExitCode](lint.ExitViolations, result)
    h.assert_array_eq_unordered[String](
      [ "safety/exhaustive-match fields.pony"
        "safety/mutation-during-iteration fields.pony"
        "safety/mutation-during-iteration nested.pony"
        "safety/mutation-during-iteration nested.pony"
        "safety/mutation-during-iteration nested.pony" ],
      found)

class \nodoc\ _TestMutationDuringIterationPaths is UnitTest
  fun name(): String => "MutationDuringIteration: tuple elements and unions"
  fun exclusion_group(): String => "ast-compile"

  fun apply(h: TestHelper) ? =>
    let source =
      """
      class Other
        fun values(): Iterator[U8] => [as U8: 1].values()
        fun ref size(): USize => 0

      primitive Example
        fun apply(p: (Array[U8], Array[U8])) =>
          for x in p._1.values() do
            p._1.clear()
            p._2.clear()
          end
        fun a(xs: (Other | Array[U8])) =>
          for x in xs.values() do xs.size() end
        fun b(xs: (Array[U8] | Other)) =>
          for x in xs.values() do xs.size() end
      """
    (let program, let sf) =
      _ASTTestHelper.compile(h, source where pass = ast.PassExpr)?
    let file = (program.module() as ast.Module).file() as ast.SourceFile
    let diags = _CollectRuleDiags(file, sf, lint.MutationDuringIteration)
    h.assert_eq[USize](1, diags.size())
    h.assert_eq[USize](8, diags(0)?.line)
    h.assert_eq[USize](12, diags(0)?.column)
