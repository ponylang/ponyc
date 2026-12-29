use "pony_compiler"

primitive SourceText
  """
  Tells what is in the source from what the compiler added.
  """
  fun has_name(
    ast: AST box,
    name: String,
    file: (Columns | None) = None)
    : Bool
  =>
    """
    Return whether the source has `name` at the position of `ast`.
    If supplied, `file` must refer to the source of `ast`.
    """
    let columns =
      match \exhaustive\ file
      | let existing: Columns => existing
      | None => Columns(ast)
      end
    let start = columns.index(ast.position())
    columns.source.at(name, start.isize()) and
      (SourceScanner.skip_name(columns.source, start) ==
        (start + name.size()))

  fun has_character(ast: AST box, character: U8): Bool =>
    """
    Return whether the source has `character` at the position of `ast`.
    """
    let columns = Columns(ast)
    SourceScanner.at(columns.source, columns.index(ast.position()), character)

  fun is_added_none(ast: AST box): Bool =>
    """
    Return whether `ast` is a `None` that the compiler added, a part of one, or
    a clause with only that. The compiler adds one for a clause that is left
    out, such as an `else`, for a `return` without a value, and at the end of a
    method that returns `None`. It has the position of a written node.
    """
    var node = ast
    try
      while true do
        // Matches `ADDED_NONE_ANNOTATION` in `src/libponyc/pass/sugar.h`. If
        // the string differs, the code before an `else` that is left out ends
        // before its last token.
        if node.has_annotation("ponyint_added_none") then return true end
        match node.id()
        | TokenIds.tk_id() | TokenIds.tk_typeref() | TokenIds.tk_newref()
        | TokenIds.tk_call()
        =>
          node = node.parent() as AST box
        else
          break
        end
      end
      _is_at_end_of_method(ast)?
    else
      false
    end

  fun _is_at_end_of_method(ast: AST box): Bool ? =>
    """
    Return whether `ast` is the `None` that the compiler adds at the end of a
    method, or a part of it. It has the position of the first statement.
    """
    var node = ast
    // The `create` of the `None`
    if
      (node.id() == TokenIds.tk_id()) and
        ((node.parent() as AST box).id() == TokenIds.tk_newref())
    then
      node = node.parent() as AST box
    end
    while node.id() != TokenIds.tk_id() do
      node =
        match node.id()
        | TokenIds.tk_call() | TokenIds.tk_newref() => node(0)?
        | TokenIds.tk_typeref() => node(1)?
        else
          error
        end
    end
    ((node.token_value() as String) == "None") and (not has_name(node, "None"))
