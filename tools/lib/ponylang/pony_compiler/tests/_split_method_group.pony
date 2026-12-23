use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _VisitSplitMethodGroup is UnitTest
  """
  `_Box2` has versions of two methods that it also gets from a trait in another
  file. The compiler puts the versions of each in a group, and both groups have
  the position of a method in the trait.
  A visit gets the versions that are in the file it started in, and nothing from
  the other file.
  """
  fun name(): String => "ast/visit_split_method_group"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "split_method_group")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassFinaliser)
    | let program: Program =>
      let file = (program.module() as Module).files().next()?
      let in_file: _FileLines ref = _FileLines(file.file)
      file.ast.visit(in_file)
      h.assert_array_eq[USize]([7; 8], in_file.ints)
      h.assert_eq[USize](0, in_file.foreign)

      let in_type: _FileLines ref = _FileLines(file.file)
      for entity in file.ast.children() do
        if entity.id() == TokenIds.tk_class() then entity.visit(in_type) end
      end
      h.assert_array_eq[USize]([7; 8], in_type.ints)
      h.assert_array_eq[USize]([7; 8], in_type.methods)
      h.assert_array_eq[USize]([7; 8], in_type.left)
      h.assert_eq[USize](0, in_type.foreign)

      let stopped: _FileLines ref = _FileLines(file.file where stop_at' = 7)
      h.assert_true(file.ast.visit(stopped) is Stop)
      h.assert_array_eq[USize]([7], stopped.ints)
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

class \nodoc\ ref _FileLines is ASTVisitor
  """
  Collects the line of each integer literal and each method, and counts the
  nodes that are in another file. Stops at the integer literal on the line
  `stop_at'`.
  """
  let _file: String
  let _stop_at: USize
  let ints: Array[USize] = Array[USize]
  let methods: Array[USize] = Array[USize]
  let left: Array[USize] = Array[USize]
  var foreign: USize = 0

  new ref create(file: String, stop_at': USize = 0) =>
    _file = file
    _stop_at = stop_at'

  fun ref visit(ast: AST box): VisitResult =>
    match ast.source_file()
    | let file: String val if file != _file => foreign = foreign + 1
    end
    if ast.id() == TokenIds.tk_int() then
      ints.push(ast.line())
      if ast.line() == _stop_at then return Stop end
    end
    if ast.id() == TokenIds.tk_fun() then methods.push(ast.line()) end
    Continue

  fun ref leave(ast: AST box): VisitResult =>
    if ast.id() == TokenIds.tk_fun() then left.push(ast.line()) end
    Continue
