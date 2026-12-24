use "pony_test"
use "../pony_compiler"

use @pass_name[Pointer[U8] val](pass: I32)

class \nodoc\ iso _PassIdsMatchCompiler is UnitTest
  """
  `PassId` repeats the compiler's pass numbering. Adding a pass to the compiler
  renumbers every pass after it, up to `PassAll`, which is always the last.
  Compare the names the compiler gives those numbers with the names `PassId`
  expects. The numbers have no gap, so the test also fails when the compiler
  has a pass that `PassId` doesn't.
  """
  fun name(): String => "PassId/match-compiler"

  fun apply(h: TestHelper) =>
    let passes: Array[(PassId, String)] =
      [ (PassParse, "parse")
        (PassSyntax, "syntax")
        (PassSugar, "sugar")
        (PassScope, "scope")
        (PassImport, "import")
        (PassNameResolution, "name")
        (PassTypeAliasRecursion, "typealias_recursion")
        (PassFlatten, "flatten")
        (PassTraits, "traits")
        (PassRefer, "refer")
        (PassExpr, "expr")
        (PassFlow, "flow")
        (PassVerify, "verify")
        (PassFinaliser, "final")
        (PassC, "c")
        (PassReach, "reach")
        (PassPaint, "paint")
        (PassLLVMIR, "ir")
        (PassBitcode, "bitcode")
        (PassAll, "all") ]

    var next: I32 = 0

    for (pass, expected) in passes.values() do
      h.assert_eq[I32](next, pass(), expected)
      h.assert_eq[String](
        expected, recover val String.copy_cstring(@pass_name(pass())) end)
      next = next + 1
    end
