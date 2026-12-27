use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _VisitSkipsPatternEq is UnitTest
  """
  A `match` calls `eq` on the value `x` of a pattern. The compiler stores the
  name of that method at the position of the pattern. The program doesn't have
  it, so neither a visit nor the position index finds it.
  """
  fun name(): String => "ast/visit_skips_pattern_eq"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "pattern_eq")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassExpr)
    | let program: Program =>
      let file = (program.module() as Module).files().next()?
      let visited: _LineNodes ref = _LineNodes(4)
      file.ast.visit(visited)
      h.assert_true(
        visited.ids.contains(TokenIds.tk_paramref()), "no pattern visited")
      h.assert_false(
        visited.names.contains("eq", {(l, r) => l == r }), "eq visited")

      let index = PositionIndex(file)
      h.assert_eq[TokenId](
        TokenIds.tk_paramref(), (index.find_node_at(4, 7) as AST box).id())
      // Just after the pattern.
      match index.find_node_at(4, 8)
      | let ast: AST box =>
        h.assert_ne[TokenId](TokenIds.tk_id(), ast.id())
      end
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

class \nodoc\ ref _LineNodes is ASTVisitor
  """
  Collects the token IDs of the nodes on one line, and the names in them.
  """
  let line: USize
  let ids: Array[TokenId] = Array[TokenId]
  let names: Array[String] = Array[String]

  new ref create(line': USize) =>
    line = line'

  fun ref visit(ast: AST box): VisitResult =>
    if ast.line() == line then
      ids.push(ast.id())

      if ast.id() == TokenIds.tk_id() then
        match ast.token_value()
        | let s: String => names.push(s)
        end
      end
    end
    Continue
