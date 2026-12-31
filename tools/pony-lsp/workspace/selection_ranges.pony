use ".."
use "json"
use "pony_compiler"

primitive SelectionRanges
  """
  Builds a textDocument/selectionRange response for a single cursor position.

  The result is a linked-list SelectionRange object — innermost range first,
  with each `parent` field pointing to the next wider ancestor — or None
  (JSON null) if the cursor is not on any AST node.

  Ancestor nodes with identical spans are collapsed: when a parent produces
  the same (start, end) as its child, it is skipped. This eliminates
  duplicate ranges produced by thin wrapper nodes such as single-child
  `tk_seq` without needing to enumerate specific token ids.

  Span computation uses a source-file-filtered visitor that excludes
  descendants from other files (e.g. trait methods merged into the class
  AST by ponyc). This prevents positions from stdlib or trait source files
  from inflating the ranges of the user's own nodes.

  The parent walk stops before `tk_module` and `tk_program` nodes, which
  span the entire compiled program rather than a single file. `tk_file`
  nodes are included — their span covers the whole current file, producing
  a useful "select all" outermost range.
  """

  fun collect(
    node: AST box,
    doc_path: String val,
    cursor: Position)
    : JSONValue
  =>
    """
    Build the SelectionRange chain from `node` out to the file. Around the code
    of a lambda or an object literal is the code that has the literal. Returns
    the innermost SelectionRange with ancestors embedded in successive `parent`
    fields, or None if no span is found.

    Something that the compiler added can be at the cursor too, such as a type.
    If `node` is in that, the chain starts at the written node there.
    """
    match _written_node(node, doc_path, cursor)
    | let written: AST box => return collect(written, doc_path, cursor)
    end

    let columns = Columns(node)
    // 1. Collect the ancestor chain, innermost first.
    let chain: Array[AST box] = Array[AST box].create(16)
    var current: (AST box | None) = node
    while current isnt None do
      match \exhaustive\ current
      | let n: AST box =>
        let nid = n.id()
        // Stop before nodes that span the whole program.
        if (nid == TokenIds.tk_module()) or (nid == TokenIds.tk_program()) then
          break
        end
        // The compiler moves the code of a lambda or an object literal to a
        // type of its own. Go on from where the literal is written.
        let literal =
          if FieldInitializer.is_field(n) then Members.entity_of(n) else n end
        let literal_use =
          match literal
          | let ast: AST box
            if TokenIds.is_entity(ast.id()) and
              DocumentSymbols.is_synthetic_entity(ast)
          =>
            Literals.use_of(ast)
          end
        // The type of a literal can end before its last initializer does.
        if (literal_use is None) or FieldInitializer.is_field(n) then
          match _SelectionStep(n)
          | let step: AST box => chain.push(step)
          end
          match _with_binding(n)
          | let binding: AST box => chain.push(binding)
          end
        end
        // The initializer of a field is written in the field, although the
        // compiler moves it to a constructor or, for an object literal, to the
        // method that has the literal.
        current =
          match (literal_use, FieldInitializer.field_of(n))
          | (let use': AST, _) => use'
          | (_, let field: AST) => field
          else
            n.parent()
          end
      | None =>
        break
      end
    end

    // 2. Build the JSON linked list from outermost to innermost, nesting as
    // we go. Walk `chain` in reverse (index chain.size()-1 down to 0).
    var result: JSONValue = None
    var last_sl: USize = 0
    var last_sc: USize = 0
    var last_el: USize = 0
    var last_ec: USize = 0

    // TODO(perf): ASTSourceSpan traverses each ancestor's entire subtree, so
    // total work is O(sum of subtree sizes) ≈ O(depth * module_node_count).
    // A bottom-up approach — one full traversal recording spans by node, then
    // reading cached values per chain entry — would reduce this to O(N).
    var i = chain.size()
    while i > 0 do
      i = i - 1
      let n =
        try
          chain(i)?
        else
          continue
        end
      match \exhaustive\ ASTSourceSpan(n, doc_path, columns, SiblingBound(n))
      | (let first: Position, let last: Position) =>
        // Note: no clamped-start correction here, unlike _symbol_ranges and
        // _node_location. Selection ranges must grow outward — an ancestor's
        // range legitimately starts before n.position() when real descendants
        // (e.g. earlier tokens in a sequence) extend the span backwards.
        // Clamping to n.position() would move a parent's start forward past
        // its own child's start, breaking the LSP containment requirement.
        //
        // A node that the compiler added, such as a capability, can end after
        // its parent or next to the cursor. The protocol doesn't allow the
        // first, and the second isn't what the cursor is on.
        var s = first
        var e = last
        if last_el > 0 then
          let parent_first = Position(last_sl, last_sc)
          let parent_last = Position(last_el, last_ec)
          if s < parent_first then s = parent_first end
          if e > parent_last then e = parent_last end
        end
        if (cursor < s) or (cursor > e) then continue end
        // Deduplicate: skip if this span is identical to the last emitted.
        let sl = s.line()
        let sc = s.column()
        let el = e.line()
        let ec = e.column()
        if (sl == last_sl) and (sc == last_sc) and
          (el == last_el) and (ec == last_ec)
        then
          continue
        end
        last_sl = sl
        last_sc = sc
        last_el = el
        last_ec = ec
        let range_json =
          columns.range(s, e)
          .to_json()
        result =
          match \exhaustive\ result
          | None =>
            JSONObject.update("range", range_json)
          | let parent_json: JSONValue =>
            JSONObject
              .update("range", range_json)
              .update("parent", parent_json)
          end
      | None =>
        None  // inverted or empty span — skip this ancestor
      end
    end
    result

  fun _with_binding(assign: AST box): (AST box | None) =>
    """
    For the assignment that the compiler makes to `x` in `with x = y do`, return
    the one with the `y`. The compiler gives the `y` to a variable of its own
    first, and that one to `x`.
    """
    try
      let value = assign(1)?
      if
        (assign.id() == TokenIds.tk_assign()) and
        (value.id() == TokenIds.tk_letref()) and
        (value(0)?.token_value() as String).at("$")
      then
        var binding = value.definitions()(0)?.parent() as AST
        if binding.id() == TokenIds.tk_let() then
          binding = binding.parent() as AST
        end
        if binding.id() == TokenIds.tk_assign() then return binding end
      end
    end
    None

  fun _written_node(
    node: AST box,
    doc_path: String val,
    cursor: Position)
    : (AST box | None)
  =>
    """
    If `node` is in something that the compiler added, return the node that is
    written at `cursor`, or the closest written node before or around it if
    there is none. Otherwise return None.
    """
    let written =
      match _around_added(node)
      | let around: AST box => around
      else
        return None
      end
    let finder =
      object ref is ASTVisitor
        // The closest node is the one that starts last.
        var found: AST box = written
        var _first: Position = Position.min()

        fun ref visit(ast: AST box): VisitResult =>
          let in_file =
            match ast.source_file()
            | let source_file: String val => source_file == doc_path
            else
              false
            end
          let first = ast.position()
          if
            in_file and (first <= cursor) and (first >= _first) and
            (ast.id() != TokenIds.tk_none()) and
            (SelectionRanges._around_added(ast) is None)
          then
            found = ast
            _first = first
          end
          Continue
      end
    try
      var file = written
      while file.id() != TokenIds.tk_file() do
        file = file.parent() as AST box
      end
      file.visit(finder)
    end
    finder.found

  fun _around_added(node: AST box): (AST box | None) =>
    """
    Return the closest written node around `node` if `node` is in something that
    the compiler added, or None. The initializer of a field is written, although
    it's in an assignment that the compiler added.
    """
    var written: (AST box | None) = None
    var current: AST box = node
    try
      while current.id() != TokenIds.tk_file() do
        if current.is_type_field_init() then return written end
        let parent = current.parent() as AST box
        if
          UnwrittenType(current) or
          Literals.is_added(current) or
          Literals.passes_value(current) or
          SourceText.is_added_none(current) or
          is_part_of_loop(current)
        then
          written = parent
        end
        current = parent
      end
    end
    written

  fun is_part_of_loop(ast: AST box): Bool =>
    """
    Return whether `ast` is a part of the `while` that the compiler makes for a
    `for`: the call of `has_next`, the `if` around it when there is more than
    one iterator, or the `try` that gets the next value. They are at the
    expression after the `in`, which isn't in them.
    """
    match ast.id()
    | TokenIds.tk_if() =>
      try _has_next_only(ast(0)?) else false end
    | TokenIds.tk_try_no_check() =>
      // A `try` for a `with` has written code.
      not (SourceText.has_name(ast, "try") or SourceText.has_name(ast, "with"))
    | TokenIds.tk_call() =>
      try _has_next_only(ast.parent() as AST) else false end
    else
      false
    end

  fun _has_next_only(ast: AST box): Bool =>
    """
    Return whether `ast` is a block that the compiler made for a call of
    `has_next`.
    """
    // The string is HAS_NEXT_ANNOTATION in src/libponyc/pass/sugar.h. If it
    // differs, pony-lsp shows code that the source doesn't have.
    ast.has_annotation("ponyint_has_next")
