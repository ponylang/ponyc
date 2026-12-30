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

class \nodoc\ iso _VisitSkipsDispatchThis is UnitTest
  """
  `TK_DISPATCHTHIS` and `TK_DISPATCHTHIS_KEPT` hold copies of the receiver
  type. `AST.is_abstract()` returns `true` for both, `AST.visit` skips them,
  and `PositionIndex` never indexes nodes inside them.
  """
  fun name(): String => "ast/visit_skips_dispatch_this"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "dispatch_this")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassExpr)
    | let program: Program =>
      let file = (program.module() as Module).files().next()?

      (let saw_direct, let saw_kept) = _find_dispatch_nodes(file.ast, h)
      h.assert_true(saw_direct, "expected TK_DISPATCHTHIS in fixture AST")
      h.assert_true(saw_kept, "expected TK_DISPATCHTHIS_KEPT in fixture AST")

      let visitor: _NoDispatchThisVisitor ref = _NoDispatchThisVisitor
      file.ast.visit(visitor)
      h.assert_false(visitor.saw_dispatch, "AST.visit visited dispatch-this")

      let index = PositionIndex(file)
      var line: USize = 1
      while line <= 16 do
        var col: USize = 1
        while col <= 65 do
          var node: (AST box | None) = index.find_node_at(line, col)
          while true do
            match \exhaustive\ node
            | let ast: AST box =>
              h.assert_ne[TokenId](TokenIds.tk_dispatchthis(), ast.id())
              h.assert_ne[TokenId](TokenIds.tk_dispatchthis_kept(), ast.id())
              node = ast.parent()
            | None => break
            end
          end
          col = col + 1
        end
        line = line + 1
      end
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

  fun _find_dispatch_nodes(ast: AST box, h: TestHelper): (Bool, Bool) =>
    var direct = false
    var kept = false
    if ast.id() == TokenIds.tk_dispatchthis() then
      direct = true
      h.assert_true(ast.is_abstract())
    elseif ast.id() == TokenIds.tk_dispatchthis_kept() then
      kept = true
      h.assert_true(ast.is_abstract())
    end
    for child in ast.children() do
      (let d, let k) = _find_dispatch_nodes(child, h)
      direct = direct or d
      kept = kept or k
    end
    (direct, kept)

class \nodoc\ ref _NoDispatchThisVisitor is ASTVisitor
  var saw_dispatch: Bool = false

  fun ref visit(ast: AST box): VisitResult =>
    if
      (ast.id() == TokenIds.tk_dispatchthis()) or
      (ast.id() == TokenIds.tk_dispatchthis_kept())
    then
      saw_dispatch = true
    end
    Continue
