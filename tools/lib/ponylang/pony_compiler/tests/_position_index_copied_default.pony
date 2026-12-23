use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _PositionIndexCopiedDefault is UnitTest
  """
  The compiler copies a default argument into each call that leaves it out. At
  its position, the index finds the one in the parameter.
  """
  fun name(): String => "position_index/copied_default"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "copied_default")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassFinaliser)
    | let program: Program =>
      let file = (program.module() as Module).files().next()?
      let node = PositionIndex(file).find_node_at(5, 23) as AST box
      h.assert_eq[TokenId](TokenIds.tk_int(), node.id())
      var parent = node.parent() as AST box
      while parent.id() == TokenIds.tk_seq() do
        parent = parent.parent() as AST box
      end
      h.assert_eq[String](
        TokenIds.string(TokenIds.tk_param()),
        TokenIds.string(parent.id()))
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end
