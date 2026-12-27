use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _PositionIndexCopiedDefault is UnitTest
  """
  The compiler copies a default argument into a call that leaves it out, if the
  receiver's type is one concrete type and the method has no `iftype`
  specializations. At its position, the index finds the one in the parameter.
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

class \nodoc\ iso _VisitSkipsCopiedDefault is UnitTest
  """
  The compiler copies a default argument into a call that leaves it out, if the
  receiver's type is one concrete type and the method has no `iftype`
  specializations. Otherwise, the call has a node without a value for it. A
  visit of the method with the call only gets the written argument. A visit of
  the file also gets the one in the parameter, once.
  """
  fun name(): String => "ast/visit_skips_copied_default"

  fun apply(h: TestHelper) ? =>
    let dir = Path.join(Path.dir(__loc.file()), "copied_default")
    match \exhaustive\ Compiler.compile(
      FilePath(FileAuth(h.env.root), dir),
      PonyPath(h.env) as String where limit = PassFinaliser)
    | let program: Program =>
      let file = (program.module() as Module).files().next()?
      let call = PositionIndex(file).find_node_at(3, 22) as AST box
      var method = call.parent() as AST box
      while method.id() != TokenIds.tk_new() do
        method = method.parent() as AST box
      end
      let in_method: _IntLines ref = _IntLines
      method.visit(in_method)
      h.assert_array_eq[USize]([3], in_method.lines)
      let in_file: _IntLines ref = _IntLines
      file.ast.visit(in_file)
      h.assert_array_eq[USize]([3; 5; 8; 11; 15], in_file.lines)

      let through_trait = PositionIndex(file).find_node_at(8, 24) as AST box
      var caller = through_trait.parent() as AST box
      while caller.id() != TokenIds.tk_fun() do
        caller = caller.parent() as AST box
      end
      let nodes: _NodeIds ref = _NodeIds
      caller.visit(nodes)
      h.assert_false(nodes.ids.contains(TokenIds.tk_omittedarg()))
      let on_callee = PositionIndex(file).find_node_at(8, 7) as AST box
      h.assert_ne[TokenId](TokenIds.tk_omittedarg(), on_callee.id())

      // The default value of the parameter of a partial application's lambda
      // has such a node in it.
      let defaults: _OmittedDefaults ref = _OmittedDefaults
      file.ast.visit(defaults)
      h.assert_eq[USize](0, defaults.count)
    | let errors: Array[Error] val =>
      h.fail("The fixture didn't compile: " + errors(0)?.msg)
    end

class \nodoc\ ref _IntLines is ASTVisitor
  """
  Collects the line of each integer literal.
  """
  let lines: Array[USize] = Array[USize]

  fun ref visit(ast: AST box): VisitResult =>
    if ast.id() == TokenIds.tk_int() then lines.push(ast.line()) end
    Continue

class \nodoc\ ref _OmittedDefaults is ASTVisitor
  """
  Counts the sequences that have only a node for an omitted argument.
  """
  var count: USize = 0

  fun ref visit(ast: AST box): VisitResult =>
    if (ast.id() == TokenIds.tk_seq()) and
      try ast(0)?.id() == TokenIds.tk_omittedarg() else false end
    then
      count = count + 1
    end
    Continue

class \nodoc\ ref _NodeIds is ASTVisitor
  """
  Collects the ID of each node.
  """
  let ids: Array[TokenId] = Array[TokenId]

  fun ref visit(ast: AST box): VisitResult =>
    ids.push(ast.id())
    Continue
