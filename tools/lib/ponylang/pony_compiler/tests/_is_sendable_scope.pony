use "files"
use "pony_test"
use "../pony_compiler"

class \nodoc\ iso _IsSendableScope is UnitTest
  """
  With a scope, a type parameter has the constraint that an `iftype` gives it
  there. Without one, and in the `else`, it has the one from its declaration.
  A type that no value has isn't sendable with or without a scope.
  """
  fun name(): String => "compile_session/is_sendable_scope"

  fun apply(h: TestHelper) ? =>
    _check(h, PassExpr)?
    // From this pass on, the compiler's AST is immutable.
    _check(h, PassReach)?

  fun _check(h: TestHelper, limit: PassId) ? =>
    let session =
      CompileSession(
        FilePath(
          FileAuth(h.env.root),
          Path.join(Path.dir(__loc.file()), "sendable_scope")),
        PonyPath(h.env) as String
        where limit = limit)
    let program =
      match \exhaustive\ session.program()
      | let program': Program => program'
      | None =>
        h.fail("The fixture didn't compile: " + session.errors()(0)?.msg)
        return
      end

    let nodes =
      object ref is ASTVisitor
        let types: Array[AST box] = Array[AST box]
        let numbers: Array[AST box] = Array[AST box]
        // One type of each kind that no value has
        let without_value: Array[AST box] = Array[AST box]

        fun ref visit(ast: AST box): VisitResult =>
          match ast.id()
          | TokenIds.tk_param() => try types.push(ast(1)?) end
          | TokenIds.tk_int() => numbers.push(ast)
          end
          match ast.ast_type()
          | let type_ast: AST =>
            match type_ast.id()
            | TokenIds.tk_dontcaretype()
            | TokenIds.tk_funtype()
            | TokenIds.tk_compile_intrinsic() => _add(type_ast)
            end
          end
          Continue

        fun ref _add(type_ast: AST) =>
          for t in without_value.values() do
            if t.id() == type_ast.id() then return end
          end
          without_value.push(type_ast)
      end
    ((program.module() as Module).file() as SourceFile).ast.visit(nodes)
    // `builtin` has methods with the body `compile_intrinsic`.
    for package in program.modules() do package.ast.visit(nodes) end
    let in_then = nodes.numbers(0)?
    let in_else = nodes.numbers(1)?

    // (type, sendable in the `then`)
    let expected =
      [ ("A", true); ("B", false); ("Array", true); ("pair", true)
        ("view", true) ]
    for (i, (type_name, narrowed)) in expected.pairs() do
      let type_ast = nodes.types(i)?
      let always = type_name == "Array"
      h.assert_eq[Bool](always, session.is_sendable(type_ast), type_name)
      h.assert_eq[Bool](
        narrowed, session.is_sendable(type_ast, in_then), type_name + " then")
      // The narrowed copy didn't change the type itself.
      h.assert_eq[Bool](
        always, session.is_sendable(type_ast), type_name + " after then")
      h.assert_eq[Bool](
        always, session.is_sendable(type_ast, in_else), type_name + " else")
    end

    h.assert_eq[USize](3, nodes.without_value.size())
    for type_ast in nodes.without_value.values() do
      let kind = TokenIds.string(type_ast.id())
      h.assert_false(session.is_sendable(type_ast), kind)
      h.assert_false(session.is_sendable(type_ast, in_then), kind + " then")
    end

    session.dispose()
    h.assert_false(session.is_sendable(nodes.types(2)?, in_then))
