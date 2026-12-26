use ".."
use "pony_compiler"

primitive _ThisHighlights
  """
  Finds each `this` that is written in the same method or field as another one,
  and so stands for the same object. The `this` in a method of an object literal
  is another object.
  """
  fun apply(node: AST box): Array[DocumentHighlight] =>
    var member: AST box = node
    try
      while (member.parent() as AST).id() != TokenIds.tk_members() do
        member = member.parent() as AST
      end
    end

    let highlights = Array[DocumentHighlight]
    let columns = Columns(node)
    let collector =
      object ref is ASTVisitor
        fun ref visit(ast: AST box): VisitResult =>
          // The compiler adds a `this` at the position of the field or the
          // method that is used on it.
          if
            (ast.id() == TokenIds.tk_this()) and
            SourceText.has_name(ast, "this")
          then
            let first = ast.position()
            let last = Position(first.line(), first.column() + 3)
            highlights.push(
              (columns.range(first, last), DocumentHighlightKind.read()))
          end
          Continue
      end
    member.visit(collector)
    highlights
