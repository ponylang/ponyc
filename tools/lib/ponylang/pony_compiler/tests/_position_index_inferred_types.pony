use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _PositionIndexInferredTypes is UnitTest
  """
  The compiler adds the type of a local variable, the element type of an array
  literal, a capture for `as`, and an assignment for the variable of a `for` and
  for an array literal at the position of written code. The index finds the
  written code.
  `Types.get_ast_type` gives its type.
  """
  fun name(): String => "position_index/inferred_types"

  fun apply(h: TestHelper) ? =>
    let expected =
      [ as (USize, USize, TokenId, String):
        (7, 13, TokenIds.tk_fletref(), "this->Foo ref")
        (8, 13, TokenIds.tk_fletref(), "this->Foo ref")
        (9, 17, TokenIds.tk_fletref(), "this->Foo ref")
        (10, 20, TokenIds.tk_match(), "Foo ref")
        (10, 21, TokenIds.tk_match(), "Foo ref")
        (10, 23, TokenIds.tk_nominal(), "Foo ref")
        // the array literal, and the variable of a `for`
        (9, 13, TokenIds.tk_seq(), "Array[this->Foo ref] ref")
        (13, 9, TokenIds.tk_let(), "Foo ref") ]
    let dir = Path.join(Path.dir(__loc.file()), "inferred_types")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassFinaliser)
    | let program: Program =>
      let file = (program.module() as Module).files().next()?
      let index = PositionIndex(file)
      for (line, column, id, type_name) in expected.values() do
        let at: String = line.string() + ":" + column.string()
        let node = index.find_node_at(line, column) as AST box
        h.assert_eq[String](
          TokenIds.string(id), TokenIds.string(node.id()), at)
        h.assert_eq[String](type_name, Types.get_ast_type(node) as String, at)
      end
      // The lowered `as` keyword is two characters wide; the space after `as`
      // does not match the synthetic `TK_MATCH` or `TK_ERROR`.
      match \exhaustive\ index.find_node_at(10, 22)
      | let node: AST box =>
        h.fail("unexpected node at 10:22: " + TokenIds.string(node.id()))
      | None => None
      end
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end
