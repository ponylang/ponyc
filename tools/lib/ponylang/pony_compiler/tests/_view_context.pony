use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _VisitSkipsViewContext is UnitTest
  """
  The viewpoint of each element of `T^->(A, B)` holds a copy of the type of the
  other element. A visit gets each type once, and the position index finds the
  one that is written there.
  """
  fun name(): String => "ast/visit_skips_view_context"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "view_context")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassExpr)
    | let program: Program =>
      let file = (program.module() as Module).files().next()?
      let refs: _TypeParamRefColumns ref = _TypeParamRefColumns(58, 63)
      file.ast.visit(refs)
      h.assert_array_eq[USize]([58; 61], refs.columns)

      for column in [as USize: 58; 61].values() do
        var node: (AST box | None) =
          PositionIndex(file).find_node_at(4, column) as AST box
        while true do
          match \exhaustive\ node
          | let ast: AST box =>
            h.assert_ne[TokenId](TokenIds.tk_viewctx(), ast.id())
            node = ast.parent()
          | None => break
          end
        end
      end
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

class \nodoc\ ref _TypeParamRefColumns is ASTVisitor
  """
  Collects the column of each type parameter reference on line 4 from column
  `first` to column `last`.
  """
  let first: USize
  let last: USize
  let columns: Array[USize] = Array[USize]

  new ref create(first': USize, last': USize) =>
    first = first'
    last = last'

  fun ref visit(ast: AST box): VisitResult =>
    if
      (ast.id() == TokenIds.tk_typeparamref()) and (ast.line() == 4) and
      (ast.pos() >= first) and (ast.pos() <= last)
    then
      columns.push(ast.pos())
    end
    Continue
