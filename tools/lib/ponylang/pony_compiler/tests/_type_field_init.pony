use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _TypeFieldInit is UnitTest
  """
  `is_type_field_init` is true for the copies of the initialisers in a
  constructor, and for nothing else. In a copy, `get` finds the names of the
  class and of the package, and not the parameters of the constructor.
  """
  fun name(): String => "ast/type_field_init"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "type_field_init")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassFinaliser)
    | let program: Program =>
      let package = (program.module() as Module).ast
      let fields = package.find_in_scope("Fields") as AST
      let found: _TypeFieldInits ref = _TypeFieldInits
      fields.visit(found)
      h.assert_array_eq[USize]([2; 3; 2; 3], found.lines)

      // Of the literals in `Main`, only the one that is an actor has a copy.
      let in_package: _TypeFieldInits ref = _TypeFieldInits
      package.visit(in_package)
      h.assert_array_eq_unordered[USize]([2; 3; 2; 3; 16], in_package.lines)

      for init in found.nodes.values() do
        h.assert_true(
          (init.get("first") as AST) == (fields.find_in_scope("first") as AST))
        h.assert_true((init.get("Fields") as AST) == fields)
        h.assert_true(init.get("arg") is None)
      end

      // The guard of the second constructor narrows `A` for its initialisers.
      let type_param = fields.find_in_scope("A") as AST
      h.assert_true((found.nodes(0)?.get("A") as AST) == type_param)
      h.assert_false((found.nodes(2)?.get("A") as AST) == type_param)

      let constructor = found.constructors(0)?
      let body = constructor(7)?
      h.assert_eq[TokenId](TokenIds.tk_seq(), body.id())
      h.assert_true(
        (body.get("arg") as AST) == (constructor.find_in_scope("arg") as AST))
      h.assert_true(body.get("no_such_name") is None)
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

class \nodoc\ ref _TypeFieldInits is ASTVisitor
  """
  Collects the constructors, the initialisers of fields, and their lines.
  """
  let constructors: Array[AST] = Array[AST]
  let nodes: Array[AST] = Array[AST]
  let lines: Array[USize] = Array[USize]

  fun ref visit(ast: AST box): VisitResult =>
    if ast.id() == TokenIds.tk_new() then
      constructors.push(AST(ast.raw, ast.strtab))
    end
    if ast.is_type_field_init() then
      nodes.push(AST(ast.raw, ast.strtab))
      lines.push(ast.line())
    end
    Continue
