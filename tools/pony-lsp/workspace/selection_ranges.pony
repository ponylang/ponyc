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

    A type that the compiler added can be at the cursor too. If `node` is in
    one, the chain starts at the written node there.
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
        // The versions of a specialized method don't have to be next to each
        // other, so there's no range for all of them.
        if nid != TokenIds.tk_methodgroup() then chain.push(n) end
        // The initializer of a field is written in the field, although its copy
        // is in a constructor.
        current =
          match FieldInitializer.field_of(n)
          | let field: AST => field
          else
            n.parent()
          end
        // The compiler moves the code of a lambda or an object literal to a
        // type of its own. Go on from where the literal is written.
        if
          TokenIds.is_entity(nid) and DocumentSymbols.is_synthetic_entity(n)
        then
          match Literals.use_of(n)
          | let use': AST => current = use'
          end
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

  fun _written_node(
    node: AST box,
    doc_path: String val,
    cursor: Position)
    : (AST box | None)
  =>
    """
    If `node` is in a type that isn't in the source, return the node that is
    written at `cursor`, or the closest written node around `node` if there is
    none. Otherwise return None.
    """
    var written: (AST box | None) = None
    var file: AST box = node
    try
      while file.id() != TokenIds.tk_file() do
        let parent = file.parent() as AST box
        if UnwrittenType(file) then written = parent end
        file = parent
      end
    end
    if written is None then return None end
    let finder =
      object ref is ASTVisitor
        var found: (AST box | None) = None
        // The compiler can add a longer name before the one at the cursor, so
        // the node that starts last is the written one.
        var _first: Position = Position.min()

        fun ref visit(ast: AST box): VisitResult =>
          let in_file =
            match ast.source_file()
            | let source_file: String val => source_file == doc_path
            else
              false
            end
          let first = ast.position()
          if in_file and (first <= cursor) and (first >= _first) then
            match ast.end_pos()
            | let last: Position if cursor <= last =>
              found = ast
              _first = first
            end
          end
          Continue
      end
    file.visit(SkipUnwrittenTypes(finder))
    match finder.found
    | let found: AST box => found
    else
      written
    end
