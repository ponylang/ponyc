use ".."
use "collections"
use "pony_compiler"

type DocumentHighlight is (LspPositionRange, I64)

primitive DocumentHighlights
  """
  Finds occurrences of a symbol for `textDocument/documentHighlight`.
  """
  fun collect(
    node: _NameAtCursor,
    file': SourceFile val): Array[DocumentHighlight]
  =>
    """
    Return the range and highlight kind of each occurrence of the symbol
    at `node` in the file, including its declaration.

    Assignments and value declarations are writes (3). A capture without
    an initializer counts as a read (2) of the captured name. Other reads
    include calls and named arguments. Method declarations, type declarations
    and type references are text (1).

    For a `this`, the result is each `this` that is written in the same method
    or field.
    """
    match node
    | let ast: AST box if ast.id() == TokenIds.tk_this() =>
      return _ThisHighlights(ast)
    end

    let target =
      match \exhaustive\ _ResolveASTTarget(node)
      | let t: _ReferenceTarget => t
      | None => return []
      end

    target.join_bindings({(v) => file'.ast.visit(v) }, false)
    target.join_versions({(visitor) => file'.ast.visit(visitor) })

    let collector = _HighlightCollector(target)
    file'.ast.visit(SkipUnwrittenTypes(collector))
    collector.highlights()

class ref _HighlightCollector is ASTVisitor
  """
  Collects one highlight per source position.
  """
  let _target: _ReferenceTarget
  let _has_parameter: Bool
  let _highlights: Array[DocumentHighlight] ref
  let _seen: Set[String]

  new ref create(target: _ReferenceTarget) =>
    _target = target
    _has_parameter = target.has_parameter()
    _highlights = Array[DocumentHighlight].create()
    _seen = Set[String].create()

  fun ref visit(ast: AST box): VisitResult =>
    // The definition of `this` is the type, but it doesn't name the type. The
    // compiler also adds one to each use of a field or a method without a
    // receiver.
    if ast.id() == TokenIds.tk_this() then
      return Continue
    end

    if _has_parameter and (ast.id() == TokenIds.tk_call()) then
      for arg in _target.named_arguments(ast).values() do
        _add(ast, arg.first, arg.last, DocumentHighlightKind.read())
      end
    end

    if _target.matches(ast) then
      // The compiler adds some declarations, and they have no name in the
      // source.
      if _target.is_declaration(ast) and (not _NameRange.is_written(ast)) then
        return Continue
      end
      let kind: I64 =
        if _is_assign_lhs(ast) then
          // LHS of any assignment — covers regular writes,
          // local decl-with-initialiser (tk_assign(tk_let/tk_var, expr)),
          // and tuple destructuring LHS (tk_assign(tk_tuple(...), ...)).
          DocumentHighlightKind.write()
        else
          _decl_or_read_kind(ast)
        end
      (let start_pos, let end_pos) = _NameRange(ast)
      _add(ast, start_pos, end_pos, kind)
    end
    Continue

  fun ref _add(
    ast: AST box,
    start_pos: Position,
    end_pos: Position,
    kind: I64)
  =>
    // A declaration and its identifier can have the same source range.
    let key: String val =
      recover val
        start_pos.line().string() + ":" + start_pos.column().string()
      end
    if not _seen.contains(key) then
      _seen.set(key)
      _highlights.push((Columns(ast).range(start_pos, end_pos), kind))
    end

  fun _is_assign_lhs(ast: AST box): Bool =>
    """
    Returns true if `ast` is on the left-hand side of a `tk_assign`,
    including when nested inside a destructuring tuple on the LHS
    (e.g. the `a` in `(a, b) = expr`).

    Ponyc wraps each tuple element in a single-child `tk_seq` node, so
    the actual parent chain is: varref → tk_seq(1 child) → tk_tuple → tk_assign.
    We traverse through both `tk_seq` (single-child) and `tk_tuple` nodes.
    """
    try
      let par = ast.parent() as AST
      if par.id() == TokenIds.tk_assign() then
        ast.sibling_idx() == 0
      elseif par.id() == TokenIds.tk_tuple() then
        _is_assign_lhs(par)
      elseif (par.id() == TokenIds.tk_seq()) and
        (par.num_children() == 1)
      then
        _is_assign_lhs(par)
      else
        false
      end
    else
      false
    end

  fun _decl_or_read_kind(ast: AST box): I64 =>
    """
    Classify a declaration or reference node that is NOT the LHS of a
    `tk_assign`.

    - Value-binding declarations (`tk_let`, `tk_var`, `tk_fvar`, `tk_flet`,
      `tk_embed`, `tk_param`, `tk_match_capture`): always Write, consistent
      with mainstream LSP implementations (clangd, rust-analyzer, tsserver).
    - Reference tokens: Read.
    - Everything else (methods, types, etc.): Text.
    """
    match ast.id()
    | TokenIds.tk_let() | TokenIds.tk_var()
    | TokenIds.tk_fvar() | TokenIds.tk_flet() | TokenIds.tk_embed()
    | TokenIds.tk_param() | TokenIds.tk_match_capture() =>
      DocumentHighlightKind.write()
    else
      _read_kind(ast.id())
    end

  fun _read_kind(id: I32): I64 =>
    """
    Map a reference token id to Read (2) or Text (1).

    Reference tokens — nodes that represent a use of a named symbol at a
    call or access site — are Read. Everything else (method/type declarations,
    type annotations) is Text.

    Note: `consume x` expressions produce a `tk_varref` or `tk_letref` for
    the consumed variable, so they are classified as Read. The LSP kind
    vocabulary has no "destructive read" concept.
    """
    match id
    | TokenIds.tk_fvarref()
    | TokenIds.tk_fletref()
    | TokenIds.tk_embedref()
    | TokenIds.tk_tupleelemref()
    | TokenIds.tk_varref()
    | TokenIds.tk_letref()
    | TokenIds.tk_paramref()
    | TokenIds.tk_funref()
    | TokenIds.tk_funapp()
    | TokenIds.tk_beref()
    | TokenIds.tk_beapp()
    | TokenIds.tk_newref()
    | TokenIds.tk_newberef()
    | TokenIds.tk_newapp()
    | TokenIds.tk_funchain()
    | TokenIds.tk_bechain()
    | TokenIds.tk_reference() =>
      DocumentHighlightKind.read()
    else
      DocumentHighlightKind.text()
    end

  fun ref highlights(): Array[DocumentHighlight] =>
    _highlights
