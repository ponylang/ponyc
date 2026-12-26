use "files"
use "pony_test"

use "../pony_compiler"

use @strtable_size[USize](table: Pointer[None] tag)

class \nodoc\ iso _LookupReadsOnly is UnitTest
  """
  Several actors can have the same program, so looking a name up, visiting the
  program, and printing its types can't change the program's table of strings.
  """
  fun name(): String => "ast/lookup_reads_only"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "inherited_kinds")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassExpr)
    | let program: Program =>
      let strtab = program.ast.strtab
      let file = ((program.module() as Module).file() as SourceFile).ast
      let module = (program.module() as Module).ast
      let before = @strtable_size(strtab)
      h.assert_true(before > 0)

      // No other test or package has this name, so the compiler hasn't seen it.
      let missing = "a_name_that_only_this_test_has"
      h.assert_true(program.ast.find_in_scope(missing) is None)
      h.assert_true(module.find_in_scope(missing) is None)
      h.assert_true(module.get(missing) is None)
      h.assert_true(file.get(missing) is None)
      h.assert_error({() ? => program(missing)? })
      h.assert_eq[USize](before, @strtable_size(strtab))

      let main = module.find_in_scope("Main") as AST
      h.assert_eq[TokenId](TokenIds.tk_actor(), main.id())
      h.assert_true(file.get("Main") isnt None)
      h.assert_no_error({() ? => program(dir)? })
      h.assert_eq[USize](before, @strtable_size(strtab))

      let printer: _PrintsTypes ref = _PrintsTypes
      for m in program.modules() do m.ast.visit(printer) end
      h.assert_true(printer.types > 1000, printer.types.string())
      h.assert_true(printer.annotated > 0, printer.annotated.string())
      h.assert_eq[USize](before, @strtable_size(strtab))

      // The name of a package is in the table, but it's not in this scope.
      let builtin = StringTab(strtab, "builtin")
      h.assert_eq[USize](before, @strtable_size(strtab))
      h.assert_true(module.find_in_scope(builtin) is None)
      h.assert_true(module.get(builtin) is None)
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

class \nodoc\ ref _PrintsTypes is ASTVisitor
  var types: USize = 0
  var annotated: USize = 0

  fun ref visit(ast: AST box): VisitResult =>
    match ast.ast_type_string()
    | let _: String => types = types + 1
    end
    if ast.has_annotation("exhaustive") then annotated = annotated + 1 end
    ast.has_annotation("an_annotation_that_only_this_test_has")
    Continue
