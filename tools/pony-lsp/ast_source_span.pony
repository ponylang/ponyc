use "pony_compiler"

primitive ASTSourceSpan
  """
  Computes the true source span of an AST node, including all descendants
  whose `source_file()` is None (synthetic container nodes) or matches
  `doc_path` (leaf tokens from the current file). Descendants whose
  source_file() names a file other than doc_path are excluded — this filters
  trait method bodies merged from other files. Types that aren't in the source,
  such as inferred ones, are excluded too. The code of a lambda or an object
  literal is included, although the compiler moves it to a type of its own.

  The AST doesn't have the brackets around code or the `end` of a block. For
  each bracket in the span, the span includes the other one, and for each block
  its `end`.

  The initializer of a field is in the span of the field, and not in those of
  the constructors, although the compiler copies it into them. The type that the
  compiler makes for a lambda, or for an object literal that isn't an actor,
  doesn't have the initializers of its fields. So its span can end before the
  last one does.

  The optional `max_pos` parameter caps the end of the computed span:
  only descendants whose end position is strictly less than `max_pos`
  contribute to it. Pass the start position of the next sibling
  entity or member to prevent synthesized constructors (ponyc inserts them for
  bare primitives, bare classes, etc.) from inflating the entity's range
  into the next entity's lines.

  `columns` is for the file `doc_path`.

  Note: AST.span() short-circuits on keyword tokens returning only the
  keyword extent; this helper always scans children to get the full body
  range. Required by any LSP response that quotes a "full declaration
  range" for entity or member declarations.

  Returns None when the computed span is inverted (should not occur for
  well-formed AST nodes).
  """

  fun apply(
    n: AST box,
    doc_path: String val,
    columns: Columns,
    max_pos: (Position | None) = None)
    : ((Position, Position) | None)
  =>
    """
    Compute the span of `n`, returning `(start, end)` in ponyc's native
    `Position` units (1-based line, 1-based column, end inclusive), or
    `None` if the computed span is inverted.
    """
    match \exhaustive\ without_end(n, doc_path, columns, max_pos)
    | (let first: Position, let last: Position) =>
      try
        (let first', let last') =
          SourceScanner.balance(
            columns.source, columns.index(first), columns.index(last))?
        (columns.position_at(first'), columns.position_at(last'))
      else
        (first, last)
      end
    | None => None
    end

  fun without_end(
    n: AST box,
    doc_path: String val,
    columns: Columns,
    max_pos: (Position | None) = None)
    : ((Position, Position) | None)
  =>
    """
    Compute the span of `n` like `apply`, but without the brackets and the
    `end` that aren't in the AST.
    """
    // Declaration nodes like tk_fun and tk_class are their keyword. Include
    // that so the keyword itself is covered even if no children are visited.
    let n_start = n.position()
    let n_end =
      match \exhaustive\ _parameters(n, columns)
      | let position: Position => position
      | None => _token_end(n, columns)
      end

    let visitor =
      object ref is ASTVisitor
        var _min: Position = n_start
        var _max: Position = n_end

        fun ref visit(child: AST box): VisitResult =>
          // Skip metadata nodes: a recorded capability change carries the
          // position of the expression that made it (which can lie outside its
          // enclosing type), and an arrow's record of `!`/`^` steps and
          // argument-order nodes are not source tokens.
          if (child.id() == TokenIds.tk_capentry()) or
            (child.id() == TokenIds.tk_viewmods()) or
            (child.id() == TokenIds.tk_argorder()) or
            (child.id() == TokenIds.tk_argindex())
          then
            return Continue
          end
          // Exclude descendants from other source files. This is the
          // primary filter for nodes that reach here via a synthetic
          // (None source_file) intermediary: AST.visit()'s own
          // _from_same_source() returns true when either side is None,
          // so a chain our_file -> None-source -> other_file can pass
          // AST.visit()'s check. The explicit test here catches that.
          // Note: returning Continue still descends into the child's
          // subtree — only the child's own position is excluded from
          // the min/max accumulation, not its descendants.
          match child.source_file()
          | let sf: String val =>
            if sf != doc_path then
              return Continue
            end
          end
          let pos = child.position()
          if pos < _min then
            _min = pos
          end
          let child_ep =
            match \exhaustive\ ASTSourceSpan._parameters(child, columns)
            | let position: Position => position
            | None => ASTSourceSpan._token_end(child, columns)
            end
          // Only extend _max if child_ep is within the allowed bound.
          // This prevents synthesized constructors (whose body tokens
          // ponyc positions at the start of the next sibling entity)
          // from inflating the span past the current entity's content.
          let ep_in_bounds =
            match \exhaustive\ max_pos
            | None => true
            | let m: Position => child_ep < m
            end
          if ep_in_bounds and (child_ep > _max) then
            _max = child_ep
          end
          match Literals.type_of(child)
          | let literal: AST =>
            for part in Literals.code(literal).values() do
              visit(part)
              FieldInitializer.visit(part, SkipUnwrittenTypes(this))
            end
          end
          Continue

        fun ref leave(child: AST box): VisitResult =>
          Continue

        fun min(): Position =>
          _min

        fun max(): Position =>
          _max
      end
    FieldInitializer.visit(n, SkipUnwrittenTypes(visitor))
    match FieldInitializer.in_literal(n)
    | let initializer: AST =>
      visitor.visit(initializer)
      FieldInitializer.visit(initializer, SkipUnwrittenTypes(visitor))
    end

    let min = visitor.min()
    let max = visitor.max()
    if min <= max then
      (min, max)
    else
      None
    end

  fun _token_end(n: AST box, columns: Columns): Position =>
    """
    Return the position of the last character of the token of `n`.

    The compiler adds words that aren't in the source, such as the `create` in
    `Foo(1)` and the capability of a type. They have the position of another
    token, and its length or none. A name can have no length too, although it's
    in the source, such as a variable that a lambda captures. So this is the
    end of what is in the source at the position.
    """
    if n.id() == TokenIds.tk_string() then
      return try n.end_pos() as Position else n.position() end
    end
    var size = n.token_len()
    if size == 0 then
      let start = columns.index(n.position())
      size = (SourceScanner.skip_name(columns.source, start) - start).max(1)
    end
    Position(n.line(), (n.pos() + size) - 1)

  fun _parameters(n: AST box, columns: Columns): (Position | None) =>
    """
    Return the position of the `(` of the parameters if `n` is a method without
    any. They aren't in the AST, and can be the end of the method. A method that
    the compiler added has none in the source.
    """
    match n.id()
    | TokenIds.tk_fun() | TokenIds.tk_be() | TokenIds.tk_new() =>
      try
        let start = columns.index(n.position())
        let keyword =
          columns.source.substring(
            start.isize(),
            SourceScanner.skip_name(columns.source, start).isize())
        if
          (n(3)?.id() == TokenIds.tk_none()) and
          ((keyword == "fun") or (keyword == "be") or (keyword == "new"))
        then
          let name_end = columns.index(_token_end(n(1)?, columns))
          columns.position_at(
            SourceScanner.parameters(columns.source, name_end + 1)?)
        end
      end
    end

primitive ASTClampedRange
  """
  Computes a clamped `LspPositionRange` from an AST node.

  Calls `ASTSourceSpan(node, doc_path, columns, max_pos)` to get the full source
  extent, then clamps the start to `node.position()`. The clamp prevents
  positions from referenced types earlier in the file (e.g. in `type`
  aliases) from pulling the start before the declaration keyword.

  `columns` is for the file of `node`.

  Returns `None` when `ASTSourceSpan` returns an inverted span.
  """
  fun apply(
    node: AST box,
    doc_path: String val,
    columns: Columns,
    max_pos: (Position | None) = None)
    : (LspPositionRange | None)
  =>
    match \exhaustive\ ASTSourceSpan(node, doc_path, columns, max_pos)
    | (let s: Position, let e: Position) =>
      let n_pos = node.position()
      let clamped_start = if s < n_pos then n_pos else s end
      columns.range(clamped_start, e)
    | None =>
      None
    end
