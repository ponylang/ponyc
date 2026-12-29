use ".."
use "pony_compiler"

primitive _NameRange
  """
  Finds what stands for the name of a definition or a reference in the source.
  A method can be called without its name: `Foo(1)` calls `create`, `a(1)` calls
  `apply`, and `a + b` calls `add`.
  """
  fun apply(ast: AST box): (Position, Position) =>
    """
    Return the first and the last position of the name of `ast`. If the name
    isn't written, that's the name of the type for a constructor. For another
    method, it's what is at the position of the call: an operator, a bracket or
    a word such as `for`.
    """
    let node = ASTIdentifier.identifier_node(ast)
    if (node.id() != TokenIds.tk_id()) or is_written(ast) then
      return node.span()
    end
    try
      let receiver = ASTIdentifier.identifier_node(ast(0)?)
      if _is_constructor(ast) and _is_name_at(receiver) then
        return receiver.span()
      end
    end
    let first = node.position()
    (first, Position(first.line(), (first.column() + _size_at(node)) - 1))

  fun is_written(ast: AST box, file: (Columns | None) = None): Bool =>
    """
    Return whether the name of `ast` is in the source at its position.
    """
    let node = ASTIdentifier.identifier_node(ast)
    can_be_written(ast, node) and _is_name_at(node, file)

  fun can_be_written(ast: AST box, node: AST box): Bool =>
    """
    Return false for implicit calls that can share a written name.
    If the result is true, the caller must still check the spelling.
    """
    match ast.id()
    | TokenIds.tk_funref() | TokenIds.tk_beref()
    | TokenIds.tk_funchain() | TokenIds.tk_bechain() =>
      // The compiler adds calls at places that can have the same name. In
      // `with dispose = a do`, it calls `dispose` on the variable, at the
      // position of the variable. In `for x in next.values() do`, it calls
      // `next` on a variable of its own, at the position of the other `next`.
      // The call that it makes for `a~foo()` is also on a variable of its own,
      // but `foo` is written there.
      try
        let receiver = ast(0)?
        if
          (receiver.id() != TokenIds.tk_this()) and
          ((receiver.position() == node.position()) or
            (_is_generated(ASTIdentifier.identifier_node(receiver)) and
              not _is_in_partial_application(ast)))
        then
          return false
        end
      end
    end
    true

  fun _is_in_partial_application(ast: AST box): Bool =>
    try
      var parent = ast.parent() as AST
      while not TokenIds.is_entity(parent.id()) do
        parent = parent.parent() as AST
      end
      Literals.is_partial_application(parent)
    else
      false
    end

  fun node_at(file: AST box, cursor: Position)
    : ((_NameAtCursor, LspPositionRange) | None)
  =>
    """
    Find the written name under the cursor. For a named argument, return
    all its parameters with the range of the name at the call.
    """
    let finder =
      object ref is ASTVisitor
        var found: ((_NameAtCursor, LspPositionRange) | None) = None

        fun ref visit(ast: AST box): VisitResult =>
          if ast.id() == TokenIds.tk_call() then
            for arg in _NamedArguments(ast, cursor).values() do
              if (arg.first <= cursor) and (cursor <= arg.last) then
                let range = Columns(ast).range(arg.first, arg.last)
                found = (arg, range)
                return Stop
              end
            end
          end
          let line = ASTIdentifier.identifier_node(ast).line()
          if (line == cursor.line()) and _NameRange.is_written(ast) then
            (let first, let last) = _NameRange(ast)
            if (first <= cursor) and (cursor <= last) then
              found = (ast, Columns(ast).range(first, last))
              return Stop
            end
          end
          Continue
      end
    file.visit(SkipUnwrittenTypes(finder))
    finder.found

  fun _is_generated(node: AST box): Bool =>
    try (node.token_value() as String).at("$") else false end

  fun _is_constructor(ast: AST box): Bool =>
    (ast.id() == TokenIds.tk_newref()) or (ast.id() == TokenIds.tk_newberef())

  fun _is_name_at(node: AST box, file: (Columns | None) = None): Bool =>
    (node.id() == TokenIds.tk_id()) and
      SourceText.has_name(node, node.nice_name(), file)

  fun _size_at(node: AST box): USize =>
    """
    Return the length of the operator or the word at the position of `node`, or
    1 if there is neither.
    """
    var size: USize = 0
    try
      let src = node.source_contents() as String box
      let start = SourceScanner.offset(src, node.line(), node.pos())?
      size = SourceScanner.skip_name(src, start) - start
      if size == 0 then
        while _is_operator(src(start + size)?) do size = size + 1 end
        // In `a==-1`, the `-` belongs to the number.
        if (size > 1) and (src((start + size) - 1)? == '-') then
          size = size - 1
        end
      end
    end
    size.max(1)

  fun _is_operator(c: U8): Bool =>
    "+-*/%<>=!~?".contains(String.from_array([c]))
