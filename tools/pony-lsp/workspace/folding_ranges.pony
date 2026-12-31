use ".."
use "collections"
use "json"
use "pony_compiler"

primitive FoldingRanges
  """
  Collects textDocument/foldingRange results for a file.

  Returns one FoldingRange per top-level type entity (class, actor, struct,
  trait, interface, primitive, type alias) and one per member (fun, be, new).
  Also returns ranges for multi-line compound expressions in method bodies and
  in the initializers of fields (if, while, repeat, match, try, and recover
  blocks).
  Single-line nodes are skipped since there is nothing to fold.

  Note: `with` is desugared to `tk_try_no_check` before typechecking, so
  `tk_with` never appears in the AST that the LSP processes. Fold ranges for
  `with` expressions are produced via the `tk_try_no_check` arm.

  Note: `ifdef` is resolved to `if` by `resolve_ifdef()` during the expr pass
  (`src/libponyc/expr/control.c`), so `tk_ifdef` never appears in the AST that
  the LSP processes. Fold ranges for `ifdef` expressions are produced via the
  `tk_if` arm.

  Note: `for` is desugared to `let` bindings and a `while` loop by
  `sugar_for()` in `src/libponyc/pass/sugar.c`, so `tk_for` never appears in
  the AST that the LSP processes. Fold ranges for `for` expressions are
  produced via the `tk_while` arm.

  End-line calculation uses a `cap` equal to the start line of the closest
  sibling that is written after the node.
  This prevents synthetic nodes introduced by desugaring (e.g. the constructor
  call injected by `with` sugar) from inflating a fold range past the entity
  or member boundary where it logically ends.

  The compiler adds a type to the file for each object literal, lambda, lambda
  type, partial application and `__loc`. It has a range if the code it was made
  from is on more than one line. Parts of a partial application's type have the
  position of the applied method, so the range ends before the next member.
  """
  fun collect(file': SourceFile val): Array[JSONValue] =>
    """
    Returns an array of folding range objects for all top-level entities,
    their members, and multi-line expressions in method bodies and in the
    initializers of fields.
    """
    let ranges: Array[JSONValue] ref = Array[JSONValue].create()
    let entities: Array[AST box] = Array[AST box]
    let synthetic_entities: Array[AST box] = Array[AST box]
    let literals = Set[Position]
    for node in file'.ast.children() do
      // Code a type inherited is folded where it is written, in its trait.
      if node.is_inherited_code() then continue end
      match node.id()
      | TokenIds.tk_class()
      | TokenIds.tk_actor()
      | TokenIds.tk_struct()
      | TokenIds.tk_primitive()
      | TokenIds.tk_trait()
      | TokenIds.tk_interface()
      | TokenIds.tk_type() =>
        if not DocumentSymbols.is_synthetic_entity(node) then
          entities.push(node)
        elseif not literals.contains(node.position()) then
          // The compiler makes a type for each copy of a literal. A literal in
          // the initializer of a field has one in each constructor.
          literals.set(node.position())
          synthetic_entities.push(node)
        end
      end
    end
    for i in entities.keys() do
      try
        let node = entities(i)?
        let cap =
          try entities(i + 1)?.line()
          else USize.max_value()
          end
        match node.id()
        | TokenIds.tk_class()
        | TokenIds.tk_actor()
        | TokenIds.tk_struct()
        | TokenIds.tk_primitive()
        | TokenIds.tk_trait()
        | TokenIds.tk_interface() =>
          _push_range(node, ranges, cap)
          _collect_members(node, ranges, cap)
        | TokenIds.tk_type() =>
          _push_range(node, ranges, cap)
        end
      end
    end
    for node in synthetic_entities.values() do
      let cap = _next_start(node.line(), entities)
      _push_range(node, ranges, cap)
      _collect_members(node, ranges, cap)
    end
    ranges

  fun _next_start(line: USize, entities: Array[AST box] box): USize =>
    """
    Returns the line of the first entity or member that starts after `line`.
    This limits the range of a type that the compiler made for a literal in one
    of the entities.
    """
    var result = USize.max_value()
    for entity in entities.values() do
      if entity.line() > line then return result.min(entity.line()) end
      result = USize.max_value()
      for member in Members(entity).values() do
        if (member.line() > line) and (not member.is_inherited_code()) then
          result = result.min(member.line())
        end
      end
    end
    result

  fun _collect_members(
    entity: AST box,
    ranges: Array[JSONValue] ref,
    entity_cap: USize)
  =>
    """
    Push a folding range for each fun, be, and new member of `entity`, and for
    the multi-line expressions in its body and in the initializer of each field.
    Each version of a specialized method has its own range.

    Members are filtered to exclude synthetic nodes: we skip any member whose
    line equals the entity's line (synthetic default constructors injected by
    ponyc) and any member whose body does not extend past its declaration line
    (synthetic single-line methods such as eq, ne, hash added for primitives).
    In a type made for a literal, a member on the line of the type has no range
    of its own, but the expressions in its body do.

    The range of a member ends before the line of the closest member that is
    written after it.
    """
    let entity_line = entity.line()
    let is_literal = DocumentSymbols.is_synthetic_entity(entity)
    // The methods of these types aren't in the source.
    if
      Literals.is_partial_application(entity) or Literals.is_location(entity)
    then
      return
    end
    for member in Members(entity).values() do
      if member.is_inherited_code() then continue end
      // The compiler adds a constructor to the type that it makes for a
      // literal. It sets the variables that the literal captures.
      if
        is_literal and
        (member.id() == TokenIds.tk_new()) and
        (not Literals.is_written_constructor(member))
      then
        continue
      end
      match member.id()
      | TokenIds.tk_fun()
      | TokenIds.tk_be()
      | TokenIds.tk_new() =>
        let sl = member.line()
        // The method of a lambda is at the position of the lambda, so the same
        // line doesn't mean that the compiler added it.
        if is_literal or (sl > entity_line) then
          let el = _end_line(member, _cap(member, entity_cap))
          if el > sl then
            // The literal has a range of its own already.
            if sl > entity_line then
              ranges.push(
                JSONObject
                  .update("startLine", sl.i64() - 1)
                  .update("endLine", el.i64() - 1))
            end
            _collect_body(member, ranges, el + 1)
          end
        end
      | TokenIds.tk_flet() | TokenIds.tk_fvar() | TokenIds.tk_embed() =>
        // Without a copy in a constructor there's nothing to fold here, and
        // finding the end of the field can mean a search of the whole file.
        if FieldInitializer.of(member) isnt None then
          _collect_body(member, ranges, _field_cap(member, entity_cap))
        end
      end
    end

  fun _field_cap(field: AST box, entity_cap: USize): USize =>
    """
    Return the line after the last one of `field`, or `entity_cap` if that is
    closer. Another member can start on the last line of `field`, so this isn't
    always the line of the next member.
    """
    try
      let path = field.source_file() as String val
      (_, let last) =
        ASTSourceSpan(field, path, Columns(field), SiblingBound(field))
          as (Position, Position)
      entity_cap.min(last.line() + 1)
    else
      entity_cap
    end

  fun _cap(member: AST box, entity_cap: USize): USize =>
    """
    Return the line of the closest member that is written after `member`, or
    `entity_cap` if there is none.
    """
    match SiblingBound(member)
    | let next: Position => next.line()
    else
      entity_cap
    end

  fun _collect_body(
    node: AST box,
    ranges: Array[JSONValue] ref,
    cap: USize)
  =>
    """
    Pushes folding ranges for the multi-line compound expressions in node, which
    is a method or a field: if, while, repeat, match, try, and recover blocks.
    tk_try_no_check covers desugared `with` expressions.

    Note: tk_object, tk_lambda, and tk_barelambda are not matched here
    because PassExpr replaces those literals with constructor calls before
    the AST reaches the LSP. Fold ranges for object/lambda expressions are
    produced via the synthetic entity classes appended to the file.

    Note: tk_ifdef is not matched here because resolve_ifdef() converts it
    to tk_if during the expr pass. Fold ranges for ifdef expressions are
    produced via the tk_if arm.

    Note: tk_for is not matched here because sugar_for() in
    src/libponyc/pass/sugar.c replaces the for node with let bindings
    and a while loop before the AST reaches the LSP. Fold ranges for for
    expressions are produced via the tk_while arm. The `if` and the `try` that
    sugar_for() adds have no range.
    """
    let collector =
      object ref is ASTVisitor
        fun ref visit(n: AST box): VisitResult =>
          match n.id()
          | TokenIds.tk_if()
          | TokenIds.tk_while()
          | TokenIds.tk_repeat()
          | TokenIds.tk_match()
          | TokenIds.tk_try()
          | TokenIds.tk_try_no_check()
          | TokenIds.tk_recover() =>
            let sl = n.line().i64() - 1
            let el = FoldingRanges._end_line(n, cap).i64() - 1
            if (el > sl) and not SelectionRanges.is_part_of_loop(n) then
              ranges.push(
                JSONObject.update("startLine", sl).update("endLine", el))
            end
          end
          Continue
      end
    FieldInitializer.visit(node, collector)

  fun _push_range(
    node: AST box,
    ranges: Array[JSONValue] ref,
    cap: USize)
  =>
    """
    Pushes a folding range for node if it spans more than one line.
    """
    let sl: I64 = node.line().i64() - 1
    let el: I64 = _end_line(node, cap).i64() - 1
    if el > sl then
      ranges.push(JSONObject.update("startLine", sl).update("endLine", el))
    end

  fun _end_line(node: AST box, cap: USize): USize =>
    """
    Returns the last line (1-indexed) of node before the line `cap`. A closing
    bracket or an `end` on a line of its own isn't in the fold.
    """
    try
      let path = node.source_file() as String val
      (_, let last) =
        ASTSourceSpan.without_end(
          node, path, Columns(node), Position(cap, 1))
          as (Position, Position)
      last.line()
    else
      node.line()
    end
